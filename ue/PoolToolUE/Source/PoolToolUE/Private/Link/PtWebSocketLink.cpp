// Owner: C1 (link). The real IPtLink; see Link/PtWebSocketLink.h for what it does.

#include "Link/PtWebSocketLink.h"

#include "Core/PtLog.h"
#include "HAL/PlatformMisc.h"
#include "Link/PtServerProcess.h"
#include "Link/PtWebSocketTransport.h"

TSharedPtr<IPtLink> PtCreateWebSocketLink()
{
	return MakeShared<FPtWebSocketLink>();
}

namespace PtLinkDetail
{
	FString Utf8ToString(const TArray<uint8>& Bytes)
	{
		const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		return FString(Converted.Length(), Converted.Get());
	}

	/** Errors of a hello with session after which the connection stays open for a plain hello (CONTRACT.md 3.3, Sessions). */
	bool IsResumeError(const FString& Code)
	{
		return Code == PtProtocol::ErrorCode::NotFound || Code == PtProtocol::ErrorCode::InvalidField || Code == PtProtocol::ErrorCode::Internal;
	}

	FPtError MakeError(const FString& Code, const FString& Message)
	{
		FPtError Error;
		Error.Code = Code;
		Error.Message = Message;
		return Error;
	}

	/** Reads the body of an answer as TBody. */
	template <class TBody>
	bool ReadAnswer(const FPtIncoming& Answer, TArray<TArray<uint8>>& /*Binaries*/, TBody& Out, FString& OutError)
	{
		return PtProtocol::ReadBody(Answer, Out, OutError);
	}

	/** Reads a shot and its trajectory frame. */
	bool ReadShot(const FPtIncoming& Answer, TArray<TArray<uint8>>& Binaries, FPtShotData& Out, FString& OutError)
	{
		FPtShot Shot;
		if (!PtProtocol::ReadBody(Answer, Shot, OutError))
		{
			return false;
		}
		if (Binaries.Num() != 1)
		{
			OutError = FString::Printf(TEXT("a shot needs 1 trajectory frame, got %d"), Binaries.Num());
			return false;
		}
		return FPtShotData::FromShot(Shot, Binaries[0], Out, OutError);
	}

	/** Counts the calls of the link's API on the stack. */
	struct FCallScope
	{
		explicit FCallScope(int32& InDepth) : Depth(InDepth) { ++Depth; }
		~FCallScope() { --Depth; }
		int32& Depth;
	};
}

FPtWebSocketLink::FPtWebSocketLink()
{
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPtWebSocketLink::TickLink));
}

FPtWebSocketLink::~FPtWebSocketLink()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	const double Grace = StopGraceSeconds();
	if (Transport.IsValid())
	{
		Transport->Close();
	}
	Transport.Reset();
	RetiredTransports.Reset();
	StopServer(Grace);
	// The callbacks belong to whoever is deleting the link; they are dropped, not called.
	Posted.Reset();
	Pending.Reset();
}

double FPtWebSocketLink::Now() const
{
	return FPlatformTime::Seconds();
}

double FPtWebSocketLink::StopGraceSeconds() const
{
	// --once ends the server when a client it welcomed leaves; before the welcome nothing
	// would end it, so it is killed at once. Its session is on disk either way.
	return Step == EStep::Connected ? 2.0 : 0.0;
}

// ---------------------------------------------------------------------------------
// Events and callbacks

void FPtWebSocketLink::Post(TUniqueFunction<void()> Action)
{
	Posted.Add(MoveTemp(Action));
}

int32 FPtWebSocketLink::Flush()
{
	if (bFlushing)
	{
		return 0;
	}
	bFlushing = true;
	int32 Count = 0;
	const TWeakPtr<bool> WeakAlive = Alive;
	while (Posted.Num() > 0)
	{
		TArray<TUniqueFunction<void()>> Batch = MoveTemp(Posted);
		Posted.Reset();
		for (TUniqueFunction<void()>& Action : Batch)
		{
			Action();
			++Count;
			if (!WeakAlive.IsValid())
			{
				return Count; // a callback deleted the link
			}
		}
	}
	bFlushing = false;
	return Count;
}

void FPtWebSocketLink::FlushOutsideCalls()
{
	if (CallDepth == 0)
	{
		Flush();
	}
}

void FPtWebSocketLink::SetStatus(EPtLinkStatus NewStatus)
{
	if (Status == NewStatus)
	{
		return;
	}
	Status = NewStatus;
	Post([this, NewStatus] { OnStatusChanged.Broadcast(NewStatus); });
}

bool FPtWebSocketLink::IsServerReady() const
{
	return Status == EPtLinkStatus::Connected && Welcome.IsSet() && (Welcome->bReady || bReadyEvent);
}

uint32 FPtWebSocketLink::GetServerProcessId() const
{
	return Server.IsValid() ? Server->GetProcessId() : 0;
}

// ---------------------------------------------------------------------------------
// Connecting

void FPtWebSocketLink::Connect(const FPtLinkOptions& InOptions)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	if (Status == EPtLinkStatus::Failed || Status == EPtLinkStatus::Disconnected)
	{
		// A link that already ended goes straight to Connecting: a Disconnected event here
		// would tell a listener that the new connection ended before it began (E1.3: the
		// game flow abandoned the game it had just started on a failed link).
		TearDown(0.0);
	}
	else if (Step != EStep::Idle || Transport.IsValid() || Server.IsValid() || Status != EPtLinkStatus::Disconnected)
	{
		Disconnect();
	}
	Options = InOptions;
	Welcome.Reset();
	LastState.Reset();
	LastError = FPtError();
	bReadyEvent = false;
	Session = Options.Mode == EPtMode::Game ? Options.Session : TOptional<FString>();
	bRecovering = false;
	RecoveryAttempts = 0;
	Timings = FTimings();
	Timings.Start = Now();
	ActiveLaunch = ServerLaunch.IsSet() ? ServerLaunch.GetValue() : FPtServerLaunch::FromRuntimePaths();
	SetStatus(EPtLinkStatus::Connecting);
	StartAttempt();
}

void FPtWebSocketLink::StartAttempt()
{
	if (Options.ServerUrl.IsSet())
	{
		OpenTransport(Options.ServerUrl.GetValue());
	}
	else if (Options.Mode == EPtMode::Game)
	{
		StartServer();
	}
	else
	{
		Fail(PtLinkError::NotConnected, FString::Printf(TEXT("%s mode connects to -PtServer=ws://127.0.0.1:<port>, and none was given"),
			PtLaunch::ModeName(Options.Mode)));
	}
}

void FPtWebSocketLink::StartServer()
{
	StopServer(0.0);
	Server = ServerFactory ? ServerFactory() : MakeUnique<FPtServerProcess>();
	FString Error;
	if (!Server->Start(ActiveLaunch, Error))
	{
		Server.Reset();
		AttemptFailed(PtLinkError::NotConnected, Error);
		return;
	}
	Timings.ServerStarted = Now();
	Step = EStep::WaitingForPort;
	StepDeadline = Timings.ServerStarted + ActiveLaunch.PortTimeoutSeconds;
}

void FPtWebSocketLink::StopServer(double GraceSeconds)
{
	if (Server.IsValid())
	{
		Server->Stop(GraceSeconds);
		Server.Reset();
	}
}

void FPtWebSocketLink::KillServer()
{
	if (Server.IsValid() && Server->IsRunning())
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] killing ptserver (pid %u) on request"), Server->GetProcessId());
		Server->Kill();
	}
}

void FPtWebSocketLink::OpenTransport(const FString& Url)
{
	RetireTransport();
	Transport = TransportFactory ? TransportFactory() : MakeUnique<FPtWebSocketTransport>();
	const uint32 TransportGeneration = ++Generation;
	Transport->OnOpened = [this, TransportGeneration] { HandleOpened(TransportGeneration); };
	Transport->OnMessage = [this, TransportGeneration](TArray<uint8>&& Message) { HandleMessage(TransportGeneration, MoveTemp(Message)); };
	Transport->OnClosed = [this, TransportGeneration](const FString& Why) { HandleClosed(TransportGeneration, Why); };
	Step = EStep::Opening;
	StepDeadline = Now() + OpenTimeoutSeconds;
	NextRequestId = 1;
	UE_LOG(LogPoolTool, Log, TEXT("[Link] connecting to %s"), *Url);
	Transport->Open(Url);
}

void FPtWebSocketLink::RetireTransport()
{
	if (Transport.IsValid())
	{
		Transport->Close();
		RetiredTransports.Add(MoveTemp(Transport));
		++Generation; // late events of the old one are ignored
	}
	Incomplete.Reset();
	IncompleteBinaries.Reset();
	BinariesExpected = 0;
}

void FPtWebSocketLink::SendHello()
{
	FPtHello Hello;
	Hello.Mode = PtLaunch::ModeName(Options.Mode);
	Hello.Client = Options.ClientName;
	if (Options.Mode == EPtMode::Game && Session.IsSet())
	{
		Hello.Session = Session;
	}
	HelloSession = Hello.Session;
	HelloId = NextRequestId++;
	Step = EStep::Hello;
	StepDeadline = Now() + HelloTimeoutSeconds;
	SendMessage(PtProtocol::BuildRequest(Hello, HelloId));
	if (HelloSession.IsSet())
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Link] hello, resuming session %s"), *HelloSession.GetValue());
	}
}

void FPtWebSocketLink::HandleOpened(uint32 TransportGeneration)
{
	if (TransportGeneration != Generation || Step != EStep::Opening)
	{
		return;
	}
	Timings.Opened = Now();
	SendHello();
	FlushOutsideCalls();
}

void FPtWebSocketLink::HandleClosed(uint32 TransportGeneration, const FString& Why)
{
	if (TransportGeneration != Generation)
	{
		return;
	}
	ConnectionClosed(Why);
	FlushOutsideCalls();
}

void FPtWebSocketLink::ConnectionClosed(const FString& Why)
{
	const EStep Was = Step;
	RetireTransport();
	if (Was == EStep::Opening || Was == EStep::Hello)
	{
		AttemptFailed(PtLinkError::NotConnected, Why);
		return;
	}
	if (Was != EStep::Connected)
	{
		return;
	}
	FailAllPending(PtLinkError::Disconnected, FString::Printf(TEXT("the connection closed before the answer came: %s"), *Why));
	ServerRequests.Reset();
	HeldRequests.Reset();
	if (Options.Mode == EPtMode::Game)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] connection to ptserver lost: %s"), *Why);
		LastError = PtLinkDetail::MakeError(PtLinkError::Disconnected, FString::Printf(TEXT("connection to ptserver lost: %s"), *Why));
		const FPtError Lost = LastError;
		Post([this, Lost] { OnError.Broadcast(Lost); });
		SetStatus(EPtLinkStatus::Lost);
		BeginRecovery();
	}
	else
	{
		// The normal end of a viewer or export session: Python stopped its server (or died).
		UE_LOG(LogPoolTool, Log, TEXT("[Link] the %s connection closed: %s"), PtLaunch::ModeName(Options.Mode), *Why);
		Step = EStep::Idle;
		Welcome.Reset();
		SetStatus(EPtLinkStatus::Disconnected);
		Post([this] { Quit(); });
	}
}

void FPtWebSocketLink::BeginRecovery()
{
	bRecovering = true;
	RecoveryAttempts = 0;
	Welcome.Reset();
	bReadyEvent = false;
	Timings = FTimings();
	Timings.Start = Now();
	if (Server.IsValid() && Server->IsRunning())
	{
		// With --once the server ends by itself once its client is gone; give it a moment.
		Step = EStep::WaitingForOldServer;
		StepDeadline = Now() + OldServerGraceSeconds;
		return;
	}
	Server.Reset();
	UE_LOG(LogPoolTool, Log, TEXT("[Link] restoring the connection%s"),
		Session.IsSet() ? *FString::Printf(TEXT(", then resuming session %s"), *Session.GetValue()) : TEXT(""));
	StartAttempt();
}

void FPtWebSocketLink::AttemptFailed(const FString& Code, const FString& Message)
{
	RetireTransport();
	if (Server.IsValid())
	{
		Server->Kill();
		Server.Reset();
	}
	if (!bRecovering)
	{
		Fail(Code, Message);
		return;
	}
	++RecoveryAttempts;
	UE_LOG(LogPoolTool, Warning, TEXT("[Link] attempt %d of %d to restore the connection failed: %s"), RecoveryAttempts, MaxRecoveryAttempts, *Message);
	if (RecoveryAttempts < MaxRecoveryAttempts)
	{
		Step = EStep::RecoveryDelay;
		StepDeadline = Now() + RecoveryDelaySeconds * RecoveryAttempts; // 1 s, 2 s, ...
		return;
	}
	Fail(Code, FString::Printf(TEXT("gave up after %d attempts to restore the connection: %s"), RecoveryAttempts, *Message));
}

void FPtWebSocketLink::Fail(const FString& Code, const FString& Message)
{
	UE_LOG(LogPoolTool, Error, TEXT("[Link] %s"), *Message);
	RetireTransport();
	StopServer(0.0);
	Step = EStep::Idle;
	bRecovering = false;
	Welcome.Reset();
	FailAllPending(Code, Message);
	ServerRequests.Reset();
	HeldRequests.Reset();
	LastError = PtLinkDetail::MakeError(Code, Message);
	SetStatus(EPtLinkStatus::Failed);
	const FPtError Failure = LastError;
	Post([this, Failure] { OnError.Broadcast(Failure); });
	if (Options.Mode != EPtMode::Game)
	{
		Post([this] { Quit(); });
	}
}

void FPtWebSocketLink::Quit()
{
	if (QuitHandler)
	{
		QuitHandler();
	}
	else if (GIsEditor)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Link] the %s connection ended; the editor keeps running"), PtLaunch::ModeName(Options.Mode));
	}
	else
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Link] the %s connection ended; quitting"), PtLaunch::ModeName(Options.Mode));
		FPlatformMisc::RequestExit(false, TEXT("FPtWebSocketLink"));
	}
}

void FPtWebSocketLink::Disconnect()
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	if (Status == EPtLinkStatus::Disconnected && Step == EStep::Idle && !Transport.IsValid() && !Server.IsValid())
	{
		return;
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Link] disconnecting"));
	TearDown(StopGraceSeconds());
	SetStatus(EPtLinkStatus::Disconnected);
}

void FPtWebSocketLink::TearDown(double GraceSeconds)
{
	RetireTransport();
	StopServer(GraceSeconds);
	Step = EStep::Idle;
	bRecovering = false;
	FailAllPending(PtLinkError::Disconnected, TEXT("the link was disconnected"));
	ServerRequests.Reset();
	HeldRequests.Reset();
	Welcome.Reset();
}

void FPtWebSocketLink::FailAllPending(const FString& Code, const FString& Message)
{
	TArray<int64> Ids;
	Pending.GetKeys(Ids);
	Ids.Sort();
	for (const int64 Id : Ids)
	{
		FPendingRequest Request;
		Pending.RemoveAndCopyValue(Id, Request);
		Post([OnFail = MoveTemp(Request.OnFail), Code, Message] { OnFail(Code, Message); });
	}
}

void FPtWebSocketLink::ExpireRequests()
{
	const double Time = Now();
	TArray<int64> Expired;
	for (const TPair<int64, FPendingRequest>& Entry : Pending)
	{
		if (Entry.Value.Deadline > 0.0 && Time > Entry.Value.Deadline)
		{
			Expired.Add(Entry.Key);
		}
	}
	Expired.Sort();
	for (const int64 Id : Expired)
	{
		FPendingRequest Request;
		Pending.RemoveAndCopyValue(Id, Request);
		const FString Message = FString::Printf(TEXT("no answer to %s within %.0f s"), *Request.Type, RequestTimeoutSeconds);
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] %s"), *Message);
		Post([OnFail = MoveTemp(Request.OnFail), Message] { OnFail(PtLinkError::Timeout, Message); });
	}
}

// ---------------------------------------------------------------------------------
// Tick

bool FPtWebSocketLink::TickLink(float /*DeltaTime*/)
{
	RetiredTransports.Reset();
	if (Server.IsValid())
	{
		// Drained on every tick, connected or not: a full pipe would stop the server.
		const TOptional<int32> Port = Server->PollPort();
		switch (Step)
		{
		case EStep::WaitingForPort:
			if (Port.IsSet())
			{
				Timings.PortLine = Now();
				UE_LOG(LogPoolTool, Log, TEXT("[Link] ptserver listens on port %d, %.2f s after its start"), Port.GetValue(),
					Timings.PortLine - Timings.ServerStarted);
				OpenTransport(FString::Printf(TEXT("ws://%s:%d"), PtProtocol::Host, Port.GetValue()));
			}
			else if (!Server->IsRunning())
			{
				const TOptional<int32> Code = Server->GetExitCode();
				AttemptFailed(PtLinkError::NotConnected, FString::Printf(TEXT("ptserver exited (code %d) before its %s line: %s (log: %s)"),
					Code.Get(-1), PtProtocol::PortLinePrefix, *Server->GetOutputTail(), *ActiveLaunch.LogFile));
			}
			else if (Now() > StepDeadline)
			{
				AttemptFailed(PtLinkError::Timeout, FString::Printf(TEXT("no %s line from ptserver within %.0f s (log: %s)"), PtProtocol::PortLinePrefix,
					ActiveLaunch.PortTimeoutSeconds, *ActiveLaunch.LogFile));
			}
			break;
		case EStep::Opening:
		case EStep::Hello:
		case EStep::Connected:
			if (!Server->IsRunning())
			{
				const TOptional<int32> Code = Server->GetExitCode();
				ConnectionClosed(FString::Printf(TEXT("ptserver exited with code %d%s%s"), Code.Get(-1),
					Server->GetOutputTail().IsEmpty() ? TEXT("") : TEXT(": "), *Server->GetOutputTail()));
			}
			break;
		case EStep::WaitingForOldServer:
			if (!Server->IsRunning() || Now() > StepDeadline)
			{
				Server->Kill();
				Server.Reset();
				UE_LOG(LogPoolTool, Log, TEXT("[Link] restoring the connection%s"),
					Session.IsSet() ? *FString::Printf(TEXT(", then resuming session %s"), *Session.GetValue()) : TEXT(""));
				StartAttempt();
			}
			break;
		default:
			break;
		}
	}
	switch (Step)
	{
	case EStep::Opening:
		if (Now() > StepDeadline)
		{
			AttemptFailed(PtLinkError::Timeout, FString::Printf(TEXT("the connection did not open within %.0f s"), OpenTimeoutSeconds));
		}
		break;
	case EStep::Hello:
		if (Now() > StepDeadline)
		{
			AttemptFailed(PtLinkError::Timeout, FString::Printf(TEXT("no answer to hello within %.0f s"), HelloTimeoutSeconds));
		}
		break;
	case EStep::RecoveryDelay:
		if (Now() >= StepDeadline)
		{
			StartAttempt();
		}
		break;
	default:
		break;
	}
	ExpireRequests();
	DeliverHeldRequests();
	Flush();
	return true;
}

// ---------------------------------------------------------------------------------
// Receiving

void FPtWebSocketLink::HandleMessage(uint32 TransportGeneration, TArray<uint8>&& Message)
{
	if (TransportGeneration != Generation)
	{
		return;
	}
	if (BinariesExpected > 0 && Incomplete.IsSet())
	{
		IncompleteBinaries.Add(MoveTemp(Message));
		if (--BinariesExpected == 0)
		{
			FPtIncoming Whole = MoveTemp(Incomplete.GetValue());
			Incomplete.Reset();
			TArray<TArray<uint8>> Binaries = MoveTemp(IncompleteBinaries);
			IncompleteBinaries.Reset();
			Dispatch(MoveTemp(Whole), MoveTemp(Binaries));
		}
	}
	else
	{
		const FString Text = PtLinkDetail::Utf8ToString(Message);
		FPtIncoming Incoming;
		FString Error;
		if (!PtProtocol::Parse(Text, Incoming, Error))
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Link] not a protocol message (%s): %s"), *Error, *Text.Left(200));
			SendMessage(PtProtocol::Build(PtLinkDetail::MakeError(PtProtocol::ErrorCode::BadMessage, Error)));
		}
		else if (Incoming.Envelope.BinaryFollows > 0)
		{
			BinariesExpected = Incoming.Envelope.BinaryFollows;
			Incomplete = MoveTemp(Incoming);
			IncompleteBinaries.Reset();
		}
		else
		{
			Dispatch(MoveTemp(Incoming), TArray<TArray<uint8>>());
		}
	}
	FlushOutsideCalls();
}

void FPtWebSocketLink::Dispatch(FPtIncoming&& Incoming, TArray<TArray<uint8>>&& Binaries)
{
	const FPtEnvelope& Envelope = Incoming.Envelope;
	if (Envelope.Re.IsSet())
	{
		const int64 Re = Envelope.Re.GetValue();
		if (Step == EStep::Hello && Re == HelloId)
		{
			HandleHelloAnswer(Incoming);
			return;
		}
		FPendingRequest Request;
		if (!Pending.RemoveAndCopyValue(Re, Request))
		{
			UE_LOG(LogPoolTool, Log, TEXT("[Link] dropping a %s that answers %lld, which nothing waits for"), *Envelope.Type, Re);
			return;
		}
		// Posted, so the callback runs in order with the events around it (shot, then state).
		Post([OnAnswer = MoveTemp(Request.OnAnswer), Answer = MoveTemp(Incoming), Frames = MoveTemp(Binaries)]() mutable { OnAnswer(Answer, Frames); });
		return;
	}
	if (Step != EStep::Connected)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] ignoring %s before the welcome"), *Envelope.Type);
		return;
	}
	if (Envelope.Id.IsSet())
	{
		HandleServerRequest(Incoming, Binaries);
		return;
	}
	HandleEvent(Incoming);
}

void FPtWebSocketLink::HandleHelloAnswer(const FPtIncoming& Incoming)
{
	const FString& Type = Incoming.Envelope.Type;
	FString Error;
	if (Type == PtProtocol::MsgType::Welcome)
	{
		FPtWelcome Parsed;
		if (!PtProtocol::ReadBody(Incoming, Parsed, Error))
		{
			Fail(PtLinkError::BadAnswer, FString::Printf(TEXT("cannot read the welcome: %s"), *Error));
			return;
		}
		Step = EStep::Connected;
		Timings.Welcome = Now();
		if (Parsed.bReady)
		{
			Timings.Ready = Timings.Welcome;
		}
		bReadyEvent = false;
		const bool bWasRecovering = bRecovering;
		bRecovering = false;
		RecoveryAttempts = 0;
		if (Options.Mode == EPtMode::Game && Parsed.bHasSession)
		{
			NoteSession(Parsed.Session);
		}
		Welcome = Parsed;
		UE_LOG(LogPoolTool, Log, TEXT("[Link] welcome from ptserver %s (pooltool %s), mode %s, ready %s%s, %.2f s after %s"), *Parsed.PtserverVersion,
			*Parsed.PooltoolVersion, *Parsed.Mode, Parsed.bReady ? TEXT("yes") : TEXT("no"),
			Parsed.Resumed.Get(false) ? *FString::Printf(TEXT(", resumed session %s"), *Parsed.Session.Get(FString())) : TEXT(""),
			Timings.Welcome - Timings.Start, bWasRecovering ? TEXT("the connection was lost") : TEXT("Connect"));
		SetStatus(EPtLinkStatus::Connected);
		return;
	}
	if (Type == PtProtocol::MsgType::Error)
	{
		FPtError Refusal;
		if (!PtProtocol::ReadBody(Incoming, Refusal, Error))
		{
			Refusal = PtLinkDetail::MakeError(PtLinkError::BadAnswer, Error);
		}
		if (HelloSession.IsSet() && PtLinkDetail::IsResumeError(Refusal.Code))
		{
			// The connection stays open for a plain hello: the game is lost, the link is not.
			LastError = PtLinkDetail::MakeError(Refusal.Code,
				FString::Printf(TEXT("cannot resume session %s: %s"), *HelloSession.GetValue(), *Refusal.Message));
			UE_LOG(LogPoolTool, Warning, TEXT("[Link] %s; continuing without it"), *LastError.Message);
			const FPtError Failure = LastError;
			Post([this, Failure] { OnError.Broadcast(Failure); });
			Session.Reset();
			SendHello();
			return;
		}
		Fail(Refusal.Code, FString::Printf(TEXT("ptserver refused hello: %s (%s)"), *Refusal.Message, *Refusal.Code));
		return;
	}
	Fail(PtLinkError::BadAnswer, FString::Printf(TEXT("expected welcome, got %s"), *Type));
}

void FPtWebSocketLink::HandleEvent(const FPtIncoming& Incoming)
{
	const FString& Type = Incoming.Envelope.Type;
	FString Error;
	if (Type == PtProtocol::MsgType::Ready)
	{
		bReadyEvent = true;
		if (Timings.Ready == 0.0)
		{
			Timings.Ready = Now();
		}
		UE_LOG(LogPoolTool, Log, TEXT("[Link] ptserver is ready, %.2f s after %s"), Timings.Ready - Timings.Start, TEXT("the start"));
		Post([this] { OnServerReady.Broadcast(); });
	}
	else if (Type == PtProtocol::MsgType::State)
	{
		FPtState State;
		if (!PtProtocol::ReadBody(Incoming, State, Error))
		{
			UE_LOG(LogPoolTool, Error, TEXT("[Link] cannot read a state event: %s"), *Error);
			const FPtError Failure = PtLinkDetail::MakeError(PtLinkError::BadAnswer, FString::Printf(TEXT("bad state event: %s"), *Error));
			Post([this, Failure] { LastError = Failure; OnError.Broadcast(Failure); });
			return;
		}
		NoteSession(State.Session);
		Post([this, State = MoveTemp(State)]
		{
			LastState = State;
			OnState.Broadcast(State);
		});
	}
	else if (Type == PtProtocol::MsgType::Error)
	{
		FPtError ServerError;
		if (!PtProtocol::ReadBody(Incoming, ServerError, Error))
		{
			ServerError = PtLinkDetail::MakeError(PtLinkError::BadAnswer, Error);
		}
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] ptserver: error %s: %s"), *ServerError.Code, *ServerError.Message);
		Post([this, ServerError] { LastError = ServerError; OnError.Broadcast(ServerError); });
	}
	else
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Link] ignoring the event %s"), *Type);
	}
}

void FPtWebSocketLink::HandleServerRequest(const FPtIncoming& Incoming, TArray<TArray<uint8>>& Binaries)
{
	const int64 Id = Incoming.Envelope.Id.GetValue();
	const FString& Type = Incoming.Envelope.Type;
	auto Refuse = [this, Id, &Type](const FString& Code, const FString& Message)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] refusing %s %lld: %s"), *Type, Id, *Message);
		SendMessage(PtProtocol::BuildAnswer(PtLinkDetail::MakeError(Code, Message), Id));
	};
	FString Error;
	if (Type == PtProtocol::MsgType::Show)
	{
		if (Options.Mode != EPtMode::Viewer)
		{
			Refuse(PtProtocol::ErrorCode::NotAllowed, FString::Printf(TEXT("show needs viewer mode; this is %s mode"), PtLaunch::ModeName(Options.Mode)));
			return;
		}
		FHeldRequest Held;
		Held.Id = Id;
		Held.bShow = true;
		if (!PtProtocol::ReadBody(Incoming, Held.Show, Error))
		{
			Refuse(PtProtocol::ErrorCode::InvalidField, Error);
			return;
		}
		if (Binaries.Num() != Held.Show.Shots.Num())
		{
			Refuse(PtProtocol::ErrorCode::InvalidField,
				FString::Printf(TEXT("show has %d shots but %d trajectory frames"), Held.Show.Shots.Num(), Binaries.Num()));
			return;
		}
		for (int32 Index = 0; Index < Held.Show.Shots.Num(); ++Index)
		{
			FPtShotData Shot;
			if (!FPtShotData::FromHeader(Held.Show.Shots[Index], Binaries[Index], Shot, Error))
			{
				Refuse(PtProtocol::ErrorCode::InvalidField, FString::Printf(TEXT("shot %d: %s"), Index, *Error));
				return;
			}
			Held.Shots.Add(MoveTemp(Shot));
		}
		UE_LOG(LogPoolTool, Log, TEXT("[Link] show %lld: %d shot(s), title '%s'"), Id, Held.Shots.Num(), *Held.Show.Title);
		ServerRequests.Add(Id);
		HeldRequests.Add(MoveTemp(Held));
		DeliverHeldRequests();
		return;
	}
	if (Type == PtProtocol::MsgType::RenderFrames)
	{
		if (Options.Mode != EPtMode::Export)
		{
			Refuse(PtProtocol::ErrorCode::NotAllowed, FString::Printf(TEXT("render_frames needs export mode; this is %s mode"), PtLaunch::ModeName(Options.Mode)));
			return;
		}
		FHeldRequest Held;
		Held.Id = Id;
		Held.bShow = false;
		if (!PtProtocol::ReadBody(Incoming, Held.RenderFrames, Error))
		{
			Refuse(PtProtocol::ErrorCode::InvalidField, Error);
			return;
		}
		FPtShotData Shot;
		if (Binaries.Num() != 1 || !FPtShotData::FromHeader(Held.RenderFrames.Shot, Binaries[0], Shot, Error))
		{
			Refuse(PtProtocol::ErrorCode::InvalidField,
				Binaries.Num() != 1 ? FString::Printf(TEXT("render_frames needs 1 trajectory frame, got %d"), Binaries.Num()) : Error);
			return;
		}
		Held.Shots.Add(MoveTemp(Shot));
		UE_LOG(LogPoolTool, Log, TEXT("[Link] render_frames %lld: %d x %d at %.1f fps"), Id, Held.RenderFrames.Width, Held.RenderFrames.Height,
			Held.RenderFrames.Fps);
		ServerRequests.Add(Id);
		HeldRequests.Add(MoveTemp(Held));
		DeliverHeldRequests();
		return;
	}
	Refuse(PtProtocol::ErrorCode::UnknownType, FString::Printf(TEXT("Unreal does not answer '%s'"), *Type));
}

void FPtWebSocketLink::DeliverHeldRequests()
{
	for (int32 Index = 0; Index < HeldRequests.Num();)
	{
		const bool bBound = HeldRequests[Index].bShow ? OnShowRequest.IsBound() : OnRenderFramesRequest.IsBound();
		if (!bBound)
		{
			++Index;
			continue;
		}
		FHeldRequest Held = MoveTemp(HeldRequests[Index]);
		HeldRequests.RemoveAt(Index);
		Post([this, Held = MoveTemp(Held)]
		{
			if (Held.bShow)
			{
				OnShowRequest.Broadcast(Held.Id, Held.Show, Held.Shots);
			}
			else
			{
				OnRenderFramesRequest.Broadcast(Held.Id, Held.RenderFrames, Held.Shots[0]);
			}
		});
	}
}

void FPtWebSocketLink::NoteSession(const TOptional<FString>& Value)
{
	if (Options.Mode != EPtMode::Game || !Value.IsSet() || Value->IsEmpty() || Session == Value)
	{
		return;
	}
	Session = Value;
	UE_LOG(LogPoolTool, Log, TEXT("[Link] session %s"), *Value.GetValue());
}

// ---------------------------------------------------------------------------------
// Sending

bool FPtWebSocketLink::SendMessage(const TSharedRef<FJsonObject>& Json, TConstArrayView<TArray<uint8>> Binaries)
{
	if (!Transport.IsValid() || (Step != EStep::Hello && Step != EStep::Connected))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] not connected; a message was not sent"));
		return false;
	}
	FString Text;
	FString Error;
	if (!PtProtocol::Serialize(Json, Text, Error))
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Link] a message was not sent: %s"), *Error);
		return false;
	}
	Transport->SendText(Text);
	for (const TArray<uint8>& Binary : Binaries)
	{
		Transport->SendBinary(Binary);
	}
	return true;
}

template <class TReply>
bool FPtWebSocketLink::CheckGameRequest(const TFunction<void(const TPtReply<TReply>&)>& OnReply)
{
	FString Code;
	FString Message;
	if (Status != EPtLinkStatus::Connected || Step != EStep::Connected)
	{
		Code = PtLinkError::NotConnected;
		Message = Status == EPtLinkStatus::Lost ? TEXT("the connection to ptserver is being restored") : TEXT("the link is not connected");
	}
	else if (Options.Mode != EPtMode::Game)
	{
		Code = PtProtocol::ErrorCode::NotAllowed;
		Message = TEXT("game requests need game mode");
	}
	else
	{
		return true;
	}
	Post([OnReply, Code, Message] { OnReply(TPtReply<TReply>::Fail(Code, Message)); });
	return false;
}

template <class TBody, class TReply>
void FPtWebSocketLink::SendGameRequest(const TBody& Body, TFunction<void(const TPtReply<TReply>&)> OnReply,
	TFunction<bool(const FPtIncoming&, TArray<TArray<uint8>>&, TReply&, FString&)> Read, const TCHAR* AnswerType)
{
	if (!CheckGameRequest<TReply>(OnReply))
	{
		return;
	}
	const int64 Id = NextRequestId++;
	FString Text;
	FString Error;
	if (!PtProtocol::Serialize(PtProtocol::BuildRequest(Body, Id), Text, Error))
	{
		Post([OnReply, Error] { OnReply(TPtReply<TReply>::Fail(PtProtocol::ErrorCode::InvalidField, Error)); });
		return;
	}
	FPendingRequest Request;
	Request.Type = TBody::MessageType;
	Request.Deadline = RequestTimeoutSeconds > 0.0 ? Now() + RequestTimeoutSeconds : 0.0;
	const FString Expected = AnswerType;
	Request.OnAnswer = [OnReply, Read, Expected](const FPtIncoming& Answer, TArray<TArray<uint8>>& Binaries)
	{
		FString ReadError;
		if (Answer.Envelope.Type == PtProtocol::MsgType::Error)
		{
			FPtError ServerError;
			if (!PtProtocol::ReadBody(Answer, ServerError, ReadError))
			{
				OnReply(TPtReply<TReply>::Fail(PtLinkError::BadAnswer, ReadError));
				return;
			}
			OnReply(TPtReply<TReply>::Fail(ServerError.Code, ServerError.Message));
			return;
		}
		if (Answer.Envelope.Type != Expected)
		{
			OnReply(TPtReply<TReply>::Fail(PtLinkError::BadAnswer, FString::Printf(TEXT("expected %s, got %s"), *Expected, *Answer.Envelope.Type)));
			return;
		}
		TReply Value;
		if (!Read(Answer, Binaries, Value, ReadError))
		{
			OnReply(TPtReply<TReply>::Fail(PtLinkError::BadAnswer, FString::Printf(TEXT("cannot read the %s: %s"), *Expected, *ReadError)));
			return;
		}
		OnReply(TPtReply<TReply>::Ok(MoveTemp(Value)));
	};
	Request.OnFail = [OnReply](const FString& Code, const FString& Message) { OnReply(TPtReply<TReply>::Fail(Code, Message)); };
	Pending.Add(Id, MoveTemp(Request));
	Transport->SendText(Text);
}

void FPtWebSocketLink::NewGame(const FPtNewGame& Request, FPtOnStateReply OnReply)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	SendGameRequest<FPtNewGame, FPtState>(Request,
		[this, OnReply](const TPtReply<FPtState>& Reply)
		{
			if (Reply.IsOk())
			{
				NoteSession(Reply.Value->Session);
				LastState = Reply.Value;
			}
			OnReply(Reply);
			if (Reply.IsOk())
			{
				OnState.Broadcast(Reply.Value.GetValue());
			}
		},
		&PtLinkDetail::ReadAnswer<FPtState>, PtProtocol::MsgType::State);
}

void FPtWebSocketLink::PlaceCueBall(const FPtPlaceCueBall& Request, FPtOnPlaceCueBallReply OnReply)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	SendGameRequest<FPtPlaceCueBall, FPtPlaceCueBallAck>(Request, MoveTemp(OnReply), &PtLinkDetail::ReadAnswer<FPtPlaceCueBallAck>, PtProtocol::MsgType::Ack);
}

void FPtWebSocketLink::CallShot(const FPtCallShot& Request, FPtOnCallShotReply OnReply)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	SendGameRequest<FPtCallShot, FPtCallShotAck>(Request, MoveTemp(OnReply), &PtLinkDetail::ReadAnswer<FPtCallShotAck>, PtProtocol::MsgType::Ack);
}

void FPtWebSocketLink::Shoot(const FPtShoot& Request, FPtOnShotReply OnReply)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	SendGameRequest<FPtShoot, FPtShotData>(Request, MoveTemp(OnReply), &PtLinkDetail::ReadShot, PtProtocol::MsgType::Shot);
}

void FPtWebSocketLink::Replay(int32 ShotIndex, FPtOnShotReply OnReply)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	FPtReplay Request;
	Request.ShotIndex = ShotIndex;
	SendGameRequest<FPtReplay, FPtShotData>(Request, MoveTemp(OnReply), &PtLinkDetail::ReadShot, PtProtocol::MsgType::Shot);
}

// ---------------------------------------------------------------------------------
// Answers to the server's requests

bool FPtWebSocketLink::CanAnswer(int64 RequestId, const TCHAR* What)
{
	if (!ServerRequests.Contains(RequestId))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] %s: no request %lld of the server waits for an answer"), What, RequestId);
		return false;
	}
	if (Status != EPtLinkStatus::Connected || Step != EStep::Connected)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Link] %s: not connected"), What);
		return false;
	}
	return true;
}

void FPtWebSocketLink::AnswerShow(int64 RequestId)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	if (CanAnswer(RequestId, TEXT("AnswerShow")))
	{
		ServerRequests.Remove(RequestId);
		SendMessage(PtProtocol::BuildAnswer(FPtAck(), RequestId));
	}
}

void FPtWebSocketLink::AnswerRenderFrames(int64 RequestId, const TArray<TArray<uint8>>& ImageFrames, bool bMore)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	if (CanAnswer(RequestId, TEXT("AnswerRenderFrames")))
	{
		FPtFrames Frames;
		Frames.Count = ImageFrames.Num();
		if (!bMore)
		{
			ServerRequests.Remove(RequestId);
		}
		SendMessage(PtProtocol::BuildAnswer(Frames, RequestId, ImageFrames.Num(), bMore), ImageFrames);
	}
}

void FPtWebSocketLink::AnswerError(int64 RequestId, const FString& Code, const FString& Message)
{
	PtLinkDetail::FCallScope Scope(CallDepth);
	if (CanAnswer(RequestId, TEXT("AnswerError")))
	{
		ServerRequests.Remove(RequestId);
		SendMessage(PtProtocol::BuildAnswer(PtLinkDetail::MakeError(Code, Message), RequestId));
	}
}
