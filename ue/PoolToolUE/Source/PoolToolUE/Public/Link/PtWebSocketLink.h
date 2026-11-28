// Owner: C1 (link). PtCreateWebSocketLink() is frozen for wave C; everything else in Link/
// is C1's.
//
// The real IPtLink (CONTRACT.md 2 and 3):
//
// Game mode. Without -PtServer the link starts the server itself,
//     python -m ptserver --once --log-file <...> --numba-cache-dir <...> --session-dir <...>
// with the paths of PtRuntimePaths (C10), reads its stdout until the PTSERVER_PORT= line
// (30 s), connects to ws://127.0.0.1:<port> and says hello. With -PtServer it connects
// there and starts nothing. When the connection breaks (the server crashed or was killed,
// or with --once it ended), the status goes to Lost, pending requests fail with
// PtLinkError::Disconnected, and the link restarts the server (or reconnects to
// -PtServer) and says hello with the session of the running game: the server rebuilds
// the game, answers welcome (resumed: true) and sends a state event (resumed: true); the
// status goes back to Connected. If the session cannot be resumed (the server answers
// not_found, invalid_field or internal), OnError says so and the link says a plain hello,
// so the game can start over. After SetMaxRecoveryAttempts failed attempts it gives up
// (Failed).
//
// Viewer and export mode. The link connects to -PtServer (a Python script started the
// server and launched Unreal), says hello and waits for the server's requests: show fires
// OnShowRequest, render_frames fires OnRenderFramesRequest, each with its shots' trajectory
// frames parsed; AnswerShow, AnswerRenderFrames and AnswerError answer them. When the
// connection closes, the status goes to Disconnected and the quit handler runs: a
// standalone game quits (FPlatformMisc::RequestExit); in the editor nothing happens.
//
// Messages: one JSON object per text message, binary messages after binary_follows; no
// compression (the engine's libwebsockets context has no extensions), any size (text is
// read from the raw frames, past the engine's 1 MB text limit).
//
// Threading: game thread only. Callbacks and events fire from the core ticker or from the
// socket's events, never inside the call that caused them.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/PtLink.h"
#include "Link/PtLinkTransport.h"

/** The WebSocket link, not yet connected (the real one since C1). */
POOLTOOLUE_API TSharedPtr<IPtLink> PtCreateWebSocketLink();

/** The real link. */
class POOLTOOLUE_API FPtWebSocketLink : public IPtLink
{
public:
	FPtWebSocketLink();
	virtual ~FPtWebSocketLink() override;

	// IPtLink
	virtual FString GetName() const override { return TEXT("websocket"); }
	virtual void Connect(const FPtLinkOptions& InOptions) override;
	virtual void Disconnect() override;
	virtual EPtLinkStatus GetStatus() const override { return Status; }
	virtual const FPtLinkOptions& GetOptions() const override { return Options; }
	virtual const TOptional<FPtWelcome>& GetWelcome() const override { return Welcome; }
	virtual bool IsServerReady() const override;
	virtual const TOptional<FPtState>& GetLastState() const override { return LastState; }
	virtual const FPtError& GetLastError() const override { return LastError; }
	virtual void NewGame(const FPtNewGame& Request, FPtOnStateReply OnReply) override;
	virtual void PlaceCueBall(const FPtPlaceCueBall& Request, FPtOnPlaceCueBallReply OnReply) override;
	virtual void CallShot(const FPtCallShot& Request, FPtOnCallShotReply OnReply) override;
	virtual void Shoot(const FPtShoot& Request, FPtOnShotReply OnReply) override;
	virtual void Replay(int32 ShotIndex, FPtOnShotReply OnReply) override;
	virtual void AnswerShow(int64 RequestId) override;
	virtual void AnswerRenderFrames(int64 RequestId, const TArray<TArray<uint8>>& ImageFrames, bool bMore) override;
	virtual void AnswerError(int64 RequestId, const FString& Code, const FString& Message) override;

	// -- Settings (before Connect) ---------------------------------------------------------

	using FTransportFactory = TFunction<TUniquePtr<IPtLinkTransport>()>;
	using FServerFactory = TFunction<TUniquePtr<IPtServerProcess>()>;

	/** Tests: connections through this factory instead of the WebSockets module. */
	void SetTransportFactory(FTransportFactory Factory) { TransportFactory = MoveTemp(Factory); }
	/** Tests: server processes through this factory instead of FPtServerProcess. */
	void SetServerFactory(FServerFactory Factory) { ServerFactory = MoveTemp(Factory); }
	/** How a game-mode link without -PtServer starts the server; default FPtServerLaunch::FromRuntimePaths() at Connect. */
	void SetServerLaunch(const FPtServerLaunch& Launch) { ServerLaunch = Launch; }
	/** Runs when a viewer or export connection closes; default: a standalone game quits. */
	void SetQuitHandler(TFunction<void()> Handler) { QuitHandler = MoveTemp(Handler); }
	/** Seconds a game request may wait for its answer before it fails with PtLinkError::Timeout (default 600; 0: no limit). */
	void SetRequestTimeout(double Seconds) { RequestTimeoutSeconds = Seconds; }
	/** Seconds the server gets to answer hello (default 300: resuming replays every shot of the game). */
	void SetHelloTimeout(double Seconds) { HelloTimeoutSeconds = Seconds; }
	/** Attempts to restart and resume after a lost game-mode connection before the link gives up (default 3). */
	void SetMaxRecoveryAttempts(int32 Attempts) { MaxRecoveryAttempts = FMath::Max(0, Attempts); }
	/** Seconds before the next attempt, times the attempts so far (default 1: 1 s, 2 s, ...). */
	void SetRecoveryDelay(double Seconds) { RecoveryDelaySeconds = FMath::Max(0.0, Seconds); }

	// -- State and tools -------------------------------------------------------------------

	/** The session a lost connection resumes: the running game's id (state.session, welcome.session). */
	const TOptional<FString>& GetSession() const { return Session; }
	/** True while a lost game-mode connection is being restored. */
	bool IsRecovering() const { return bRecovering; }
	/** The id of the server process this link started, 0 if none runs. */
	uint32 GetServerProcessId() const;
	/** Kill the server this link started, as a crash would (tests, tools); the link notices and recovers. */
	void KillServer();
	/** Requests waiting for their answer. */
	int32 NumPendingRequests() const { return Pending.Num(); }
	/** Deliver every queued callback and event now (the core ticker does it every frame). Returns how many. */
	int32 Flush();
	/** One tick of the link now, as the core ticker does every frame: the server's output, deadlines, held requests, Flush (tests). */
	void Tick() { TickLink(0.0f); }

	/** When the steps of the last connection happened, FPlatformTime::Seconds(); 0: not (yet). */
	struct FTimings
	{
		/** Connect, or the start of the recovery. */
		double Start = 0.0;
		double ServerStarted = 0.0;
		double PortLine = 0.0;
		double Opened = 0.0;
		double Welcome = 0.0;
		/** welcome.ready, or the ready event. */
		double Ready = 0.0;
	};
	const FTimings& GetTimings() const { return Timings; }

private:
	enum class EStep : uint8
	{
		Idle,
		/** The server process runs; waiting for its port line. */
		WaitingForPort,
		/** Waiting for the transport to open. */
		Opening,
		/** hello sent, waiting for welcome. */
		Hello,
		Connected,
		/** Lost: waiting for the old server to end before starting a new one. */
		WaitingForOldServer,
		/** Lost: waiting before the next attempt. */
		RecoveryDelay,
	};

	struct FPendingRequest
	{
		FString Type;
		/** FPlatformTime::Seconds() after which the request fails with Timeout; 0: never. */
		double Deadline = 0.0;
		/** Reads the answer (or its error) and calls the user's callback. */
		TFunction<void(const FPtIncoming& Answer, TArray<TArray<uint8>>& Binaries)> OnAnswer;
		TFunction<void(const FString& Code, const FString& Message)> OnFail;
	};

	/** A request of the server, kept until a listener is bound (the viewer binds when its world begins play). */
	struct FHeldRequest
	{
		int64 Id = 0;
		bool bShow = true;
		FPtShow Show;
		TArray<FPtShotData> Shots;
		FPtRenderFrames RenderFrames;
	};

	bool TickLink(float DeltaTime);
	void Post(TUniqueFunction<void()> Action);
	/** Flush, unless a call of the link's API is running (events never fire inside the call that caused them). */
	void FlushOutsideCalls();
	void SetStatus(EPtLinkStatus NewStatus);
	double Now() const;
	/** Seconds a server this link started gets to end by itself when the link closes (2 s once welcomed, else 0). */
	double StopGraceSeconds() const;

	void StartAttempt();
	void StartServer();
	void OpenTransport(const FString& Url);
	void RetireTransport();
	void StopServer(double GraceSeconds);
	/** Disconnect without the status change: transport, server, step, pending requests. */
	void TearDown(double GraceSeconds);
	void SendHello();
	void AttemptFailed(const FString& Code, const FString& Message);
	void Fail(const FString& Code, const FString& Message);
	void BeginRecovery();
	void ConnectionClosed(const FString& Why);
	void FailAllPending(const FString& Code, const FString& Message);
	void ExpireRequests();
	void DeliverHeldRequests();
	void Quit();

	void HandleOpened(uint32 TransportGeneration);
	void HandleMessage(uint32 TransportGeneration, TArray<uint8>&& Message);
	void HandleClosed(uint32 TransportGeneration, const FString& Why);
	void Dispatch(FPtIncoming&& Incoming, TArray<TArray<uint8>>&& Binaries);
	void HandleHelloAnswer(const FPtIncoming& Incoming);
	void HandleEvent(const FPtIncoming& Incoming);
	void HandleServerRequest(const FPtIncoming& Incoming, TArray<TArray<uint8>>& Binaries);
	void NoteSession(const TOptional<FString>& Value);

	/** Send one message and its binaries (nothing in between); false (logged) if it could not be sent. */
	bool SendMessage(const TSharedRef<FJsonObject>& Json, TConstArrayView<TArray<uint8>> Binaries = TConstArrayView<TArray<uint8>>());
	/** Send a game request; Read turns its answer of type AnswerType into the reply. */
	template <class TBody, class TReply>
	void SendGameRequest(const TBody& Body, TFunction<void(const TPtReply<TReply>&)> OnReply,
		TFunction<bool(const FPtIncoming&, TArray<TArray<uint8>>&, TReply&, FString&)> Read, const TCHAR* AnswerType);
	/** Whether a game request may be sent now; posts its failure otherwise. */
	template <class TReply>
	bool CheckGameRequest(const TFunction<void(const TPtReply<TReply>&)>& OnReply);
	/** Whether the server's request RequestId waits for an answer and can get one; logs otherwise. */
	bool CanAnswer(int64 RequestId, const TCHAR* What);

	EPtLinkStatus Status = EPtLinkStatus::Disconnected;
	EStep Step = EStep::Idle;
	FPtLinkOptions Options;
	TOptional<FPtWelcome> Welcome;
	bool bReadyEvent = false;
	TOptional<FPtState> LastState;
	FPtError LastError;
	TOptional<FString> Session;

	FTransportFactory TransportFactory;
	FServerFactory ServerFactory;
	TOptional<FPtServerLaunch> ServerLaunch;
	TFunction<void()> QuitHandler;
	double RequestTimeoutSeconds = 600.0;
	double HelloTimeoutSeconds = 300.0;
	double OpenTimeoutSeconds = 10.0;
	/** Seconds the old server gets to end by itself after a lost connection (--once ends it). */
	double OldServerGraceSeconds = 3.0;
	int32 MaxRecoveryAttempts = 3;
	double RecoveryDelaySeconds = 1.0;

	TUniquePtr<IPtLinkTransport> Transport;
	/** Closed transports, freed on the next tick (never inside their own events). */
	TArray<TUniquePtr<IPtLinkTransport>> RetiredTransports;
	/** Counts transports, so that late events of a retired one are ignored. */
	uint32 Generation = 0;
	TUniquePtr<IPtServerProcess> Server;
	FPtServerLaunch ActiveLaunch;

	/** Deadline of the current step (WaitingForPort, Opening, Hello, WaitingForOldServer, RecoveryDelay). */
	double StepDeadline = 0.0;
	bool bRecovering = false;
	int32 RecoveryAttempts = 0;
	/** The session the last hello carried (to tell a failed resume from other hello errors). */
	TOptional<FString> HelloSession;
	int64 HelloId = 0;

	/** Each side numbers its own requests per connection, from 1. */
	int64 NextRequestId = 1;
	TMap<int64, FPendingRequest> Pending;
	/** Requests of the server (show, render_frames) not yet answered completely. */
	TSet<int64> ServerRequests;
	TArray<FHeldRequest> HeldRequests;

	/** A text message whose binary messages are still coming. */
	TOptional<FPtIncoming> Incomplete;
	TArray<TArray<uint8>> IncompleteBinaries;
	int32 BinariesExpected = 0;

	TArray<TUniqueFunction<void()>> Posted;
	bool bFlushing = false;
	/** Calls of the link's API on the stack. */
	int32 CallDepth = 0;
	FTSTicker::FDelegateHandle TickerHandle;
	/** Guards Flush against a callback that deletes the link. */
	TSharedRef<bool> Alive = MakeShared<bool>(true);
	FTimings Timings;
};
