// Owner: C9 (game flow). See PtFlowTestLink.h.

#include "Game/Tests/PtFlowTestLink.h"

#if WITH_DEV_AUTOMATION_TESTS

FPtFlowTestLink::FPtFlowTestLink(TSharedRef<FPtMockLink> InMock)
	: MockLink(InMock)
{
	MockLink->OnStatusChanged.AddRaw(this, &FPtFlowTestLink::RelayStatus);
	MockLink->OnServerReady.AddRaw(this, &FPtFlowTestLink::RelayReady);
	MockLink->OnState.AddRaw(this, &FPtFlowTestLink::RelayState);
	MockLink->OnError.AddRaw(this, &FPtFlowTestLink::RelayError);
}

FPtFlowTestLink::~FPtFlowTestLink()
{
	MockLink->OnStatusChanged.RemoveAll(this);
	MockLink->OnServerReady.RemoveAll(this);
	MockLink->OnState.RemoveAll(this);
	MockLink->OnError.RemoveAll(this);
}

void FPtFlowTestLink::ScriptNextShot(bool bLegal, const FString& Reason, bool bGameOver, const FString& Winner)
{
	FShotScript Script;
	Script.bLegal = bLegal;
	Script.Reason = Reason;
	Script.bGameOver = bGameOver;
	Script.Winner = Winner;
	NextShot = Script;
}

void FPtFlowTestLink::NewGame(const FPtNewGame& Request, FPtOnStateReply OnReply)
{
	GameOver.Reset();
	Played.Reset();
	StatesToDrop = 0;
	TFunction<void(FPtState&)> CurrentFilter = StateFilter;
	MockLink->NewGame(Request, [OnReply, CurrentFilter](const TPtReply<FPtState>& Reply)
	{
		if (!Reply.IsOk() || !CurrentFilter)
		{
			OnReply(Reply);
			return;
		}
		TPtReply<FPtState> Changed = Reply;
		CurrentFilter(Changed.Value.GetValue());
		OnReply(Changed);
	});
}

void FPtFlowTestLink::Shoot(const FPtShoot& Request, FPtOnShotReply OnReply)
{
	const TOptional<FShotScript> Script = NextShot;
	NextShot.Reset();
	const bool bLose = bLoseNextShot;
	bLoseNextShot = false;
	if (Script.IsSet() && Script->bGameOver)
	{
		GameOver = Script;
	}
	if (bLose)
	{
		++StatesToDrop;
	}
	// The index this shot gets on the server: the shots played so far.
	const int32 ExpectedIndex = MockLink->GetLastState().IsSet() ? MockLink->GetLastState()->ShotNumber : 0;
	// The test link outlives every answer the mock queues (tests flush before they end).
	MockLink->Shoot(Request, [this, OnReply, Script, bLose, ExpectedIndex](const TPtReply<FPtShotData>& Reply)
	{
		// Played on the server also when its answer was lost with the connection (wave D: the
		// mock now fails answers in flight with Disconnected, as C1's link does).
		const bool bLostAnswer = !Reply.IsOk() && Reply.Error.Code == PtLinkError::Disconnected;
		if (Script.IsSet() && (Reply.IsOk() || bLostAnswer))
		{
			Played.Add(Reply.IsOk() ? Reply.Value->Header.Index : ExpectedIndex, Script.GetValue());
		}
		if (bLose && Reply.IsOk())
		{
			OnReply(TPtReply<FPtShotData>::Fail(PtLinkError::Disconnected, TEXT("test: the connection broke during the shot")));
			return;
		}
		if (!Script.IsSet() || !Reply.IsOk())
		{
			OnReply(Reply);
			return;
		}
		TPtReply<FPtShotData> Changed = Reply;
		ApplyScript(Script.GetValue(), Changed.Value.GetValue());
		OnReply(Changed);
	});
}

void FPtFlowTestLink::Replay(int32 ShotIndex, FPtOnShotReply OnReply)
{
	MockLink->Replay(ShotIndex, [this, OnReply](const TPtReply<FPtShotData>& Reply)
	{
		const FShotScript* Script = Reply.IsOk() ? Played.Find(Reply.Value->Header.Index) : nullptr;
		if (Script == nullptr)
		{
			OnReply(Reply);
			return;
		}
		TPtReply<FPtShotData> Changed = Reply;
		ApplyScript(*Script, Changed.Value.GetValue());
		OnReply(Changed);
	});
}

void FPtFlowTestLink::ApplyScript(const FShotScript& Script, FPtShotData& Shot)
{
	FPtShotResult Result = Shot.Result.Get(FPtShotResult());
	Result.bLegal = Script.bLegal;
	Result.Reason = Script.Reason;
	Result.bTurnOver = !Script.bLegal;
	Result.bGameOver = Script.bGameOver;
	Result.Winner.Reset();
	if (Script.bGameOver && !Script.Winner.IsEmpty())
	{
		Result.Winner = Script.Winner;
	}
	Shot.Result = Result;
}

void FPtFlowTestLink::Filter(FPtState& State) const
{
	if (GameOver.IsSet())
	{
		State.bGameOver = true;
		State.Winner.Reset();
		if (!GameOver->Winner.IsEmpty())
		{
			State.Winner = GameOver->Winner;
		}
	}
	if (StateFilter)
	{
		StateFilter(State);
	}
}

void FPtFlowTestLink::RelayState(const FPtState& State)
{
	if (StatesToDrop > 0 && !State.Resumed.Get(false))
	{
		--StatesToDrop; // lost with the connection
		return;
	}
	FPtState Changed = State;
	Filter(Changed);
	LastState = Changed;
	OnState.Broadcast(Changed);
}

#endif // WITH_DEV_AUTOMATION_TESTS
