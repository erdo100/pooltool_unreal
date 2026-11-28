// Mock (shared, owner: the integrator).

#include "Mock/PtMockLink.h"

#include "Core/PtLog.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace PtMockDetail
{
	TSharedPtr<FJsonObject> ReadJsonFile(const FString& Path, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return nullptr;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Text), Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("%s is not a JSON object"), *Path);
			return nullptr;
		}
		return Root;
	}

	/** The "fixture" block of a golden shot's .json: its table and game type. */
	bool ReadFixtureInfo(const FString& Name, FString& OutTable, FString& OutGameType)
	{
		FString Error;
		const TSharedPtr<FJsonObject> Root = ReadJsonFile(PtLaunch::GetFixtureDir() + Name + TEXT(".json"), Error);
		const TSharedPtr<FJsonObject>* Fixture = nullptr;
		if (!Root.IsValid() || !Root->TryGetObjectField(TEXT("fixture"), Fixture))
		{
			return false;
		}
		return (*Fixture)->TryGetStringField(TEXT("table"), OutTable) && (*Fixture)->TryGetStringField(TEXT("game_type"), OutGameType);
	}

	double WrapPhi(double Phi)
	{
		double Wrapped = FMath::Fmod(Phi, 360.0);
		return Wrapped < 0.0 ? Wrapped + 360.0 : Wrapped;
	}
}

FPtMockLink::FPtMockLink()
{
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPtMockLink::Tick));
}

FPtMockLink::~FPtMockLink()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
}

bool FPtMockLink::Tick(float /*DeltaTime*/)
{
	if (bAutoFlush && Pending.Num() > 0)
	{
		Flush();
	}
	return true;
}

void FPtMockLink::Queue(TFunction<void()> Action)
{
	Pending.Add(FPending{MoveTemp(Action), nullptr});
}

void FPtMockLink::QueueAnswer(TFunction<void()> Action, TFunction<void(const FString&, const FString&)> Fail)
{
	Pending.Add(FPending{MoveTemp(Action), MoveTemp(Fail)});
}

namespace PtMockDetail
{
	/** The failure form of a reply callback, for QueueAnswer. */
	template <class TReply>
	TFunction<void(const FString&, const FString&)> FailWith(const TFunction<void(const TPtReply<TReply>&)>& OnReply)
	{
		return [OnReply](const FString& Code, const FString& Message) { OnReply(TPtReply<TReply>::Fail(Code, Message)); };
	}

	/**
	 * Why ptserver refuses a spot of the ball-in-hand area (Match.place_cue_ball): empty when
	 * inside. The numbers are copied from ptserver/game.py and pooltool's snooker spots, not
	 * taken from C11's PtBallInHandArea, so a test against this mock notices when C11's
	 * area drifts from the server's (E3.8).
	 */
	FString OutsideServerArea(const FString& BallInHand, const FPtTableGeometry& Table, double X, double Y)
	{
		constexpr double HeadString = 0.25; // ptserver.game.HEAD_STRING
		constexpr double Eps = 1e-9;        // ptserver.game._EPS
		if (BallInHand == PtProtocol::BallInHand::BehindLine)
		{
			const double Line = HeadString * Table.L;
			return Y > Line + Eps ? FString::Printf(TEXT("behind the head string only (y <= %.4f m)"), Line) : FString();
		}
		if (BallInHand == PtProtocol::BallInHand::Semicircle)
		{
			// pooltool.layouts.snooker_color_locs: brown (0.5, 0.2045), green x 0.333, yellow x 0.666.
			const double Cx = 0.5 * Table.W;
			const double Cy = 0.2045 * Table.L;
			const double Radius = (0.666 - 0.333) / 2.0 * Table.W;
			const bool bOutside = Y > Cy + Eps || FMath::Sqrt(FMath::Square(X - Cx) + FMath::Square(Y - Cy)) > Radius + Eps;
			return bOutside ? FString(TEXT("inside the D only")) : FString();
		}
		return FString();
	}
}

int32 FPtMockLink::Flush()
{
	int32 Count = 0;
	const TWeakPtr<bool> WeakAlive = Alive;
	while (Pending.Num() > 0)
	{
		TArray<FPending> Batch = MoveTemp(Pending);
		Pending.Reset();
		for (FPending& Item : Batch)
		{
			Item.Action();
			++Count;
			if (!WeakAlive.IsValid())
			{
				return Count; // a callback deleted the link
			}
		}
	}
	return Count;
}

void FPtMockLink::SetStatus(EPtLinkStatus NewStatus)
{
	if (Status == NewStatus)
	{
		return;
	}
	Status = NewStatus;
	Queue([this, NewStatus] { OnStatusChanged.Broadcast(NewStatus); });
}

bool FPtMockLink::LoadGameData(FString& OutError)
{
	if (CannedWelcome.IsSet())
	{
		return true;
	}
	const FString Path = PtLaunch::GetFixtureDir() + TEXT("protocol/mock_game.json");
	const TSharedPtr<FJsonObject> Root = PtMockDetail::ReadJsonFile(Path, OutError);
	if (!Root.IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* WelcomeJson = nullptr;
	const TSharedPtr<FJsonObject>* StatesJson = nullptr;
	const TSharedPtr<FJsonObject>* ShotsJson = nullptr;
	if (!Root->TryGetObjectField(TEXT("welcome"), WelcomeJson) || !Root->TryGetObjectField(TEXT("states"), StatesJson) ||
		!Root->TryGetObjectField(TEXT("shots"), ShotsJson))
	{
		OutError = FString::Printf(TEXT("%s needs welcome, states and shots"), *Path);
		return false;
	}
	FPtWelcome ParsedWelcome;
	if (!FPtWelcome::FromJson(**WelcomeJson, ParsedWelcome, OutError))
	{
		OutError = FString::Printf(TEXT("%s, welcome: %s"), *Path, *OutError);
		return false;
	}
	TMap<FString, FPtState> States;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*StatesJson)->Values)
	{
		FPtState State;
		if (!Entry.Value.IsValid() || Entry.Value->Type != EJson::Object || !FPtState::FromJson(*Entry.Value->AsObject(), State, OutError))
		{
			OutError = FString::Printf(TEXT("%s, state %s: %s"), *Path, *Entry.Key, *OutError);
			return false;
		}
		States.Add(Entry.Key, MoveTemp(State));
	}
	TMap<FString, FString> Shots;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*ShotsJson)->Values)
	{
		Shots.Add(Entry.Key, Entry.Value.IsValid() ? Entry.Value->AsString() : FString());
	}
	CannedWelcome = MoveTemp(ParsedWelcome);
	CannedStates = MoveTemp(States);
	CannedShotNames = MoveTemp(Shots);
	return true;
}

void FPtMockLink::Connect(const FPtLinkOptions& InOptions)
{
	Options = InOptions;
	Welcome.Reset();
	LastState.Reset();
	LastError = FPtError();
	SetStatus(EPtLinkStatus::Connecting);

	FString Error;
	if (!LoadGameData(Error))
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Mock] %s"), *Error);
		LastError.Code = PtLinkError::BadAnswer;
		LastError.Message = Error;
		SetStatus(EPtLinkStatus::Failed);
		const FPtError Failure = LastError;
		Queue([this, Failure] { OnError.Broadcast(Failure); });
		return;
	}

	FPtWelcome NewWelcome = CannedWelcome.GetValue();
	NewWelcome.Mode = PtLaunch::ModeName(Options.Mode);
	NewWelcome.bReady = true;
	NewWelcome.Resumed.Reset();
	NewWelcome.Table.Reset();
	NewWelcome.BallSet.Reset();
	NewWelcome.BallRadius.Reset();
	TOptional<FPtState> Resumed;
	if (Options.Mode != EPtMode::Game)
	{
		NewWelcome.TableGeometries.Reset();
		NewWelcome.GameDefaults.Reset();
		NewWelcome.bHasSession = false;
		NewWelcome.Session.Reset();
	}
	else if (Options.Session.IsSet())
	{
		// The running game resumes as it is; a canned session ("mock-<game type>") starts its game.
		if (!(ServerState.IsSet() && ServerState->Session == Options.Session))
		{
			for (const TPair<FString, FPtState>& Entry : CannedStates)
			{
				FPtNewGame Request;
				Request.GameType = Entry.Key;
				FPtState Started;
				if (Entry.Value.Session == Options.Session && StartGame(Request, Started, Error))
				{
					break;
				}
			}
		}
		if (ServerState.IsSet() && ServerState->Session == Options.Session)
		{
			Resumed = ServerState.GetValue();
			Resumed->Table = TableGeometry;
			Resumed->Resumed = true;
		}
		if (!Resumed.IsSet())
		{
			LastError.Code = PtProtocol::ErrorCode::NotFound;
			LastError.Message = FString::Printf(TEXT("no session %s"), *Options.Session.GetValue());
			const FPtError Failure = LastError;
			Queue([this, Failure] { OnError.Broadcast(Failure); });
		}
		else
		{
			NewWelcome.Session = Resumed->Session;
			NewWelcome.bHasSession = true;
			NewWelcome.Resumed = true;
			NewWelcome.Table = TableGeometry;
			NewWelcome.BallSet = Resumed->BallSet;
			NewWelcome.BallRadius = Resumed->BallRadius;
		}
	}
	else
	{
		ServerState.Reset();
		GameType.Reset();
		Played.Reset();
		NewWelcome.bHasSession = true;
		NewWelcome.Session.Reset();
		NewWelcome.Resumed = false;
	}

	Queue([this, NewWelcome, Resumed]
	{
		Welcome = NewWelcome;
		Status = EPtLinkStatus::Connected;
		OnStatusChanged.Broadcast(EPtLinkStatus::Connected);
		if (Resumed.IsSet())
		{
			LastState = Resumed;
			OnState.Broadcast(Resumed.GetValue());
		}
		if (bAutoRequest && Options.Mode == EPtMode::Viewer)
		{
			SimulateShow();
		}
		else if (bAutoRequest && Options.Mode == EPtMode::Export)
		{
			SimulateRenderFrames(TEXT("pool_pot"), 230, 144, 30.0);
		}
	});
	// Connected only once the welcome is delivered; until then requests fail like on a real link.
}

void FPtMockLink::Disconnect()
{
	if (Status == EPtLinkStatus::Disconnected)
	{
		return;
	}
	SetStatus(EPtLinkStatus::Disconnected);
	Welcome.Reset();
}

void FPtMockLink::SimulateConnectionLoss()
{
	// As on a real link (C1): the answers still on their way fail with Disconnected. Queued
	// events (status, state) are left alone.
	for (FPending& Item : Pending)
	{
		if (Item.Fail)
		{
			TFunction<void(const FString&, const FString&)> Fail = MoveTemp(Item.Fail);
			Item.Action = [Fail] { Fail(PtLinkError::Disconnected, TEXT("mock: connection lost")); };
			Item.Fail = nullptr;
		}
	}
	SetStatus(EPtLinkStatus::Lost);
	LastError.Code = PtLinkError::Disconnected;
	LastError.Message = TEXT("mock: connection lost");
	const FPtError Failure = LastError;
	Queue([this, Failure] { OnError.Broadcast(Failure); });
}

template <class TReply>
bool FPtMockLink::CheckGameRequest(const TFunction<void(const TPtReply<TReply>&)>& OnReply, bool bNeedsGame)
{
	auto Fail = [this, &OnReply](const FString& Code, const FString& Message)
	{
		TFunction<void(const TPtReply<TReply>&)> Callback = OnReply;
		Queue([Callback, Code, Message] { Callback(TPtReply<TReply>::Fail(Code, Message)); });
		return false;
	};
	if (NextFailure.IsSet())
	{
		const FPtError Failure = NextFailure.GetValue();
		NextFailure.Reset();
		return Fail(Failure.Code, Failure.Message);
	}
	if (Status != EPtLinkStatus::Connected)
	{
		return Fail(PtLinkError::NotConnected, TEXT("the mock link is not connected"));
	}
	if (Options.Mode != EPtMode::Game)
	{
		return Fail(PtProtocol::ErrorCode::NotAllowed, TEXT("game requests need game mode"));
	}
	if (bNeedsGame && !ServerState.IsSet())
	{
		return Fail(PtProtocol::ErrorCode::NotAllowed, TEXT("no game: send new_game first"));
	}
	if (bNeedsGame && ServerState->bGameOver)
	{
		return Fail(PtProtocol::ErrorCode::NotAllowed, TEXT("the game is over"));
	}
	return true;
}

FPtState FPtMockLink::StateAtShotStart() const
{
	FPtState State = ServerState.GetValue();
	if (const FPtState* Canned = CannedStates.Find(GameType))
	{
		State.Balls = Canned->Balls;
	}
	return State;
}

void FPtMockLink::QueueStateEvent()
{
	FPtState Event = ServerState.GetValue();
	Event.Table.Reset();
	Event.Resumed.Reset();
	Queue([this, Event]
	{
		LastState = Event;
		OnState.Broadcast(Event);
	});
}

bool FPtMockLink::StartGame(const FPtNewGame& Request, FPtState& OutState, FString& OutError)
{
	const FPtState* Canned = CannedStates.Find(Request.GameType);
	const FString* ShotName = CannedShotNames.Find(Request.GameType);
	if (Canned == nullptr || ShotName == nullptr)
	{
		OutError = FString::Printf(TEXT("unknown game type '%s'"), *Request.GameType);
		return false;
	}
	FPtShotData Shot;
	if (!LoadFixtureShot(*ShotName, Shot, OutError))
	{
		return false;
	}
	FPtState State = *Canned;
	const TOptional<TMap<FString, FPtTableGeometry>>& Tables = CannedWelcome->TableGeometries;
	if (Request.Table.IsSet() && Request.Table.GetValue() != State.TableName && Tables.IsSet() && Tables->Contains(Request.Table.GetValue()))
	{
		State.TableName = Request.Table.GetValue();
		State.Table = Tables->FindChecked(Request.Table.GetValue());
	}
	if (Request.Players.IsSet())
	{
		State.Players = Request.Players.GetValue();
		State.Scores.Reset();
		for (const FPtPlayer& Player : State.Players)
		{
			State.Scores.Add(Player.Name, 0.0);
		}
	}
	State.Settings.bEnforceRules = Request.bEnforceRules;
	State.Settings.bThreeDimensional = Request.bThreeDimensional;
	State.Settings.bCueCollision = Request.bCueCollision;
	State.ActivePlayer = 0;
	State.ShotNumber = 0;
	State.bGameOver = false;
	State.Winner.Reset();
	State.Log = {FString::Printf(TEXT("mock: new %s game"), *Request.GameType)};

	GameType = Request.GameType;
	GameShot = Shot;
	Played.Reset();
	TableGeometry = State.Table.Get(FPtTableGeometry());
	ServerState = State;
	ServerState->Table.Reset();
	OutState = MoveTemp(State);
	return true;
}

void FPtMockLink::NewGame(const FPtNewGame& Request, FPtOnStateReply OnReply)
{
	if (!CheckGameRequest<FPtState>(OnReply, false))
	{
		return;
	}
	FPtState State;
	FString Error;
	if (!StartGame(Request, State, Error))
	{
		const FString Code = CannedStates.Contains(Request.GameType) ? PtProtocol::ErrorCode::Internal : PtProtocol::ErrorCode::InvalidField;
		Queue([OnReply, Code, Error] { OnReply(TPtReply<FPtState>::Fail(Code, Error)); });
		return;
	}
	QueueAnswer([this, OnReply, State]
	{
		LastState = State;
		OnReply(TPtReply<FPtState>::Ok(State));
		OnState.Broadcast(State);
	}, PtMockDetail::FailWith<FPtState>(OnReply));
}

void FPtMockLink::PlaceCueBall(const FPtPlaceCueBall& Request, FPtOnPlaceCueBallReply OnReply)
{
	if (!CheckGameRequest<FPtPlaceCueBallAck>(OnReply, true))
	{
		return;
	}
	auto Fail = [this, &OnReply](const FString& Code, const FString& Message)
	{
		Queue([OnReply, Code, Message] { OnReply(TPtReply<FPtPlaceCueBallAck>::Fail(Code, Message)); });
	};
	FPtState& State = ServerState.GetValue();
	if (State.BallInHand == PtProtocol::BallInHand::None)
	{
		Fail(PtProtocol::ErrorCode::NotAllowed, TEXT("no ball in hand"));
		return;
	}
	const FString BallId = Request.Ball.Get(State.CueBall);
	FPtBall* Ball = State.Balls.FindByPredicate([&BallId](const FPtBall& Candidate) { return Candidate.Id == BallId; });
	if (Ball == nullptr)
	{
		Fail(PtProtocol::ErrorCode::NotFound, FString::Printf(TEXT("no ball '%s'"), *BallId));
		return;
	}
	FPtPlaceCueBallAck Ack;
	const double R = Ball->Radius;
	const double X = Request.Pos.X;
	const double Y = Request.Pos.Y;
	if (State.Movable.IsSet() && !State.Movable->Contains(BallId))
	{
		Ack.Reason = FString::Printf(TEXT("'%s' may not be moved"), *BallId);
	}
	else if (X < R || X > TableGeometry.W - R || Y < R || Y > TableGeometry.L - R)
	{
		Ack.Reason = TEXT("outside the playing surface");
	}
	else if (const FString Area = PtMockDetail::OutsideServerArea(State.BallInHand, TableGeometry, X, Y); !Area.IsEmpty())
	{
		Ack.Reason = Area;
	}
	else
	{
		for (const FPtBall& Other : State.Balls)
		{
			const double Dx = Other.Pos.X - X;
			const double Dy = Other.Pos.Y - Y;
			if (Other.Id != BallId && Other.bOnTable && Dx * Dx + Dy * Dy <= FMath::Square(R + Other.Radius))
			{
				Ack.Reason = FString::Printf(TEXT("overlaps the '%s' ball"), *Other.Id);
				break;
			}
		}
	}
	Ack.bOk = Ack.Reason.IsEmpty();
	if (Ack.bOk)
	{
		Ball->Pos = PoolToolCore::PtVector{X, Y, R};
		Ball->bOnTable = true;
	}
	Ack.Pos = Ball->Pos;
	QueueAnswer([OnReply, Ack] { OnReply(TPtReply<FPtPlaceCueBallAck>::Ok(Ack)); }, PtMockDetail::FailWith<FPtPlaceCueBallAck>(OnReply));
}

void FPtMockLink::CallShot(const FPtCallShot& Request, FPtOnCallShotReply OnReply)
{
	if (!CheckGameRequest<FPtCallShotAck>(OnReply, true))
	{
		return;
	}
	auto Fail = [this, &OnReply](const FString& Code, const FString& Message)
	{
		Queue([OnReply, Code, Message] { OnReply(TPtReply<FPtCallShotAck>::Fail(Code, Message)); });
	};
	FPtState& State = ServerState.GetValue();
	if (!State.bCallShot)
	{
		Fail(PtProtocol::ErrorCode::NotAllowed, TEXT("this shot needs no call"));
		return;
	}
	const FPtBall* Ball = State.Balls.FindByPredicate([&Request](const FPtBall& Candidate) { return Candidate.Id == Request.Ball; });
	if (Ball == nullptr)
	{
		Fail(PtProtocol::ErrorCode::NotFound, FString::Printf(TEXT("no ball '%s'"), *Request.Ball));
		return;
	}
	if (!TableGeometry.Pockets.ContainsByPredicate([&Request](const FPtPocket& Pocket) { return Pocket.Id == Request.Pocket; }))
	{
		Fail(PtProtocol::ErrorCode::NotFound, FString::Printf(TEXT("no pocket '%s'"), *Request.Pocket));
		return;
	}
	FPtCallShotAck Ack;
	if (!Ball->bOnTable || !State.LegalTargets.Contains(Request.Ball))
	{
		Ack.Reason = FString::Printf(TEXT("ball %s is not a legal target"), *Request.Ball);
	}
	Ack.bOk = Ack.Reason.IsEmpty();
	if (Ack.bOk)
	{
		State.BallCall = Request.Ball;
		State.PocketCall = Request.Pocket;
		State.Log = {FString::Printf(TEXT("mock: called %s in %s"), *Request.Ball, *Request.Pocket)};
	}
	QueueAnswer([OnReply, Ack] { OnReply(TPtReply<FPtCallShotAck>::Ok(Ack)); }, PtMockDetail::FailWith<FPtCallShotAck>(OnReply));
}

void FPtMockLink::Shoot(const FPtShoot& Request, FPtOnShotReply OnReply)
{
	if (!CheckGameRequest<FPtShotData>(OnReply, true))
	{
		return;
	}
	auto Fail = [this, &OnReply](const FString& Code, const FString& Message)
	{
		Queue([OnReply, Code, Message] { OnReply(TPtReply<FPtShotData>::Fail(Code, Message)); });
	};
	const bool bFinite = FMath::IsFinite(Request.V0) && FMath::IsFinite(Request.Phi) && FMath::IsFinite(Request.Theta) &&
		FMath::IsFinite(Request.A) && FMath::IsFinite(Request.B);
	if (!bFinite || Request.V0 <= 0.0 || Request.V0 > 15.0 || Request.Theta < 0.0 || Request.Theta > 90.0 ||
		Request.A * Request.A + Request.B * Request.B > 1.0)
	{
		Fail(PtProtocol::ErrorCode::InvalidField, TEXT("V0 must be in (0, 15], theta in [0, 90], a*a + b*b <= 1"));
		return;
	}
	FPtState& State = ServerState.GetValue();
	if (State.bCallShot && (!State.BallCall.IsSet() || !State.PocketCall.IsSet()))
	{
		Fail(PtProtocol::ErrorCode::NotAllowed, TEXT("call ball and pocket first"));
		return;
	}

	const FString CueBall = Request.CueBall.Get(State.CueBall);
	if (!State.Balls.ContainsByPredicate([&CueBall](const FPtBall& Ball) { return Ball.Id == CueBall; }))
	{
		Fail(PtProtocol::ErrorCode::NotFound, FString::Printf(TEXT("no ball '%s'"), *CueBall));
		return;
	}
	if (State.Cueable.IsSet() && !State.Cueable->Contains(CueBall))
	{
		// As ptserver's check_stroke (E3.8): a ball the state does not offer is refused.
		Fail(PtProtocol::ErrorCode::InvalidField, FString::Printf(TEXT("'%s' may not be struck now"), *CueBall));
		return;
	}
	FPtShotData Shot = GameShot;
	Shot.Header.Index = Played.Num();
	Shot.bReplay = false;
	FPtCue Cue;
	Cue.V0 = Request.V0;
	Cue.Phi = PtMockDetail::WrapPhi(Request.Phi);
	Cue.Theta = Request.Theta;
	Cue.A = Request.A;
	Cue.B = Request.B;
	Cue.CueBall = CueBall;
	Shot.Cue = Cue;

	const int32 NumPlayers = FMath::Max(1, State.Players.Num());
	FPtShotResult Result = GameShot.Result.Get(FPtShotResult());
	Result.Player = State.Players.IsValidIndex(State.ActivePlayer) ? State.Players[State.ActivePlayer].Name : FString();
	Result.NextPlayer = Result.bTurnOver ? (State.ActivePlayer + 1) % NumPlayers : State.ActivePlayer;
	Result.Score = State.Scores;
	Result.bGameOver = false;
	Result.Winner.Reset();
	Shot.Result = Result;
	Played.Add(Shot);
	ShootRequests.Add(Request);

	FPtState Next = StateAtShotStart();
	Next.ShotNumber = Played.Num();
	if (Result.bTurnOver)
	{
		Next.Inning += 1;
	}
	Next.ActivePlayer = Result.NextPlayer;
	Next.BallCall.Reset();
	Next.PocketCall.Reset();
	Next.Log = {FString::Printf(TEXT("mock: shot %d played; the balls go back to the golden shot's start"), Played.Num())};
	ServerState = Next;

	QueueAnswer([OnReply, Shot] { OnReply(TPtReply<FPtShotData>::Ok(Shot)); }, PtMockDetail::FailWith<FPtShotData>(OnReply));
	QueueStateEvent();
}

void FPtMockLink::Replay(int32 ShotIndex, FPtOnShotReply OnReply)
{
	if (!CheckGameRequest<FPtShotData>(OnReply, false))
	{
		return;
	}
	if (!Played.IsValidIndex(ShotIndex))
	{
		const FString Message = FString::Printf(TEXT("no shot %d; %d shot(s) played"), ShotIndex, Played.Num());
		Queue([OnReply, Message] { OnReply(TPtReply<FPtShotData>::Fail(PtProtocol::ErrorCode::NotFound, Message)); });
		return;
	}
	FPtShotData Shot = Played[ShotIndex];
	Shot.bReplay = true;
	QueueAnswer([OnReply, Shot] { OnReply(TPtReply<FPtShotData>::Ok(Shot)); }, PtMockDetail::FailWith<FPtShotData>(OnReply));
}

void FPtMockLink::SetBallInHand(const FString& Mode)
{
	if (!ServerState.IsSet())
	{
		return;
	}
	ServerState->BallInHand = Mode;
	ServerState->Movable = TArray<FString>{ServerState->CueBall};
	QueueStateEvent();
}

void FPtMockLink::SetMovable(const TOptional<TArray<FString>>& Movable)
{
	if (!ServerState.IsSet())
	{
		return;
	}
	ServerState->Movable = Movable;
	QueueStateEvent();
}

void FPtMockLink::SetCallShotRequired(bool bRequired)
{
	if (!ServerState.IsSet())
	{
		return;
	}
	ServerState->bCallShot = bRequired;
	ServerState->BallCall.Reset();
	ServerState->PocketCall.Reset();
	QueueStateEvent();
}

void FPtMockLink::FailNextRequest(const FString& Code, const FString& Message)
{
	FPtError Failure;
	Failure.Code = Code;
	Failure.Message = Message;
	NextFailure = Failure;
}

TArray<FString> FPtMockLink::GetFixtureNames() const
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(PtLaunch::GetFixtureDir() + TEXT("*.pttr")), true, false);
	TArray<FString> Names;
	for (const FString& File : Files)
	{
		Names.Add(FPaths::GetBaseFilename(File));
	}
	Names.Sort();
	return Names;
}

bool FPtMockLink::LoadFixtureShot(const FString& Name, FPtShotData& Out, FString& OutError)
{
	const FString Dir = PtLaunch::GetFixtureDir();
	FString Text;
	TArray<uint8> Frame;
	if (!FFileHelper::LoadFileToString(Text, *(Dir + Name + TEXT(".json"))) || !FFileHelper::LoadFileToArray(Frame, *(Dir + Name + TEXT(".pttr"))))
	{
		OutError = FString::Printf(TEXT("fixture '%s' not found in %s"), *Name, *Dir);
		return false;
	}
	FPtIncoming Incoming;
	FPtShot Shot;
	if (!PtProtocol::Parse(Text, Incoming, OutError) || !PtProtocol::ReadBody(Incoming, Shot, OutError))
	{
		OutError = FString::Printf(TEXT("fixture '%s': %s"), *Name, *OutError);
		return false;
	}
	return FPtShotData::FromShot(Shot, Frame, Out, OutError);
}

bool FPtMockLink::LoadSceneShot(const FString& Name, int32 Index, FPtShotData& Out, FString& OutError) const
{
	FString TableName;
	FString FixtureGameType;
	if (!LoadFixtureShot(Name, Out, OutError))
	{
		return false;
	}
	if (!PtMockDetail::ReadFixtureInfo(Name, TableName, FixtureGameType))
	{
		OutError = FString::Printf(TEXT("fixture '%s' has no fixture.table and fixture.game_type"), *Name);
		return false;
	}
	Out.Header.Index = Index;
	Out.Cue.Reset();
	Out.Result.Reset();
	Out.bReplay = false;
	const TOptional<TMap<FString, FPtTableGeometry>>& Tables = CannedWelcome->TableGeometries;
	if (!Tables.IsSet() || !Tables->Contains(TableName))
	{
		OutError = FString::Printf(TEXT("no geometry for table %s in mock_game.json"), *TableName);
		return false;
	}
	Out.Header.Table = Tables->FindChecked(TableName);
	const FPtState* State = CannedStates.Find(FixtureGameType);
	TArray<FPtShotBall> Balls;
	for (int32 BallIndex = 0; BallIndex < Out.Trajectory->NumBalls(); ++BallIndex)
	{
		FPtShotBall Ball;
		Ball.Id = Out.Trajectory->GetBallId(BallIndex);
		const FPtBall* Known = State != nullptr ? State->Balls.FindByPredicate([&Ball](const FPtBall& B) { return B.Id == Ball.Id; }) : nullptr;
		Ball.Radius = Known != nullptr ? Known->Radius : (State != nullptr ? State->BallRadius : 0.028575);
		Ball.BallSet = Known != nullptr ? Known->BallSet : (State != nullptr ? State->BallSet : TOptional<FString>());
		Balls.Add(Ball);
	}
	Out.Header.Balls = Balls;
	return true;
}

int64 FPtMockLink::SimulateShow(const TArray<FString>& FixtureNames, bool bParallel, const FString& Title)
{
	FString Error;
	if (Status != EPtLinkStatus::Connected || Options.Mode != EPtMode::Viewer || !LoadGameData(Error))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Mock] SimulateShow needs a connected viewer-mode link %s"), *Error);
		return 0;
	}
	FPtShow Show;
	Show.Title = Title;
	Show.bParallel = bParallel;
	TArray<FPtShotData> Shots;
	for (const FString& Name : FixtureNames.Num() > 0 ? FixtureNames : GetFixtureNames())
	{
		FPtShotData Shot;
		if (!LoadSceneShot(Name, Shots.Num(), Shot, Error))
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Mock] skipping fixture %s: %s"), *Name, *Error);
			continue;
		}
		Show.Shots.Add(Shot.Header);
		Shots.Add(MoveTemp(Shot));
	}
	const int64 Id = NextRequestId++;
	Queue([this, Id, Show, Shots] { OnShowRequest.Broadcast(Id, Show, Shots); });
	return Id;
}

int64 FPtMockLink::SimulateRenderFrames(const FString& FixtureName, int32 Width, int32 Height, double Fps, bool bGray)
{
	FString Error;
	FPtShotData Shot;
	if (Status != EPtLinkStatus::Connected || Options.Mode != EPtMode::Export || !LoadGameData(Error) ||
		!LoadSceneShot(FixtureName, 0, Shot, Error))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Mock] SimulateRenderFrames needs a connected export-mode link and a fixture %s"), *Error);
		return 0;
	}
	FPtRenderFrames Request;
	Request.Shot = Shot.Header;
	Request.Width = Width;
	Request.Height = Height;
	Request.Fps = Fps;
	Request.bGray = bGray;
	const int64 Id = NextRequestId++;
	Queue([this, Id, Request, Shot] { OnRenderFramesRequest.Broadcast(Id, Request, Shot); });
	return Id;
}

void FPtMockLink::AnswerShow(int64 RequestId)
{
	FAnswer Answer;
	Answer.RequestId = RequestId;
	Answer.Type = PtProtocol::MsgType::Ack;
	Answers.Add(Answer);
}

void FPtMockLink::AnswerRenderFrames(int64 RequestId, const TArray<TArray<uint8>>& ImageFrames, bool bMore)
{
	FAnswer Answer;
	Answer.RequestId = RequestId;
	Answer.Type = PtProtocol::MsgType::Frames;
	Answer.FrameCount = ImageFrames.Num();
	Answer.bMore = bMore;
	Answers.Add(Answer);
	ReceivedFrames.Append(ImageFrames);
}

void FPtMockLink::AnswerError(int64 RequestId, const FString& Code, const FString& /*Message*/)
{
	FAnswer Answer;
	Answer.RequestId = RequestId;
	Answer.Type = PtProtocol::MsgType::Error;
	Answer.ErrorCode = Code;
	Answers.Add(Answer);
}
