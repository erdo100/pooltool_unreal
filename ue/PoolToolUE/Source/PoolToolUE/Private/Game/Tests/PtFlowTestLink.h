// Owner: C9 (game flow). A test double for the game-flow tests: a FPtMockLink with a script.
//
// The mock answers every shoot with its game type's golden shot, which is always legal and
// never ends the game. The game flow must also see fouls, game over and shots lost with
// the connection, so this link passes everything to and from the mock and changes what
// the script says on the way:
//   ScriptNextShot   the next shot's result (legal, reason, game over, winner), also in
//                    its replays; game over stays in every later state of this game
//   LoseNextShot     the next shoot is played by the mock, but its answer fails with
//                    PtLinkError::Disconnected and its state event never arrives, as when
//                    the connection breaks while the server simulates
//   SetStateFilter   changes every state passed on (answers and events)
// Control the mock itself (Flush, SetBallInHand, SetCallShotRequired,
// SimulateConnectionLoss, ...) through Mock().

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Mock/PtMockLink.h"

class FPtFlowTestLink : public IPtLink
{
public:
	explicit FPtFlowTestLink(TSharedRef<FPtMockLink> InMock);
	virtual ~FPtFlowTestLink() override;

	FPtMockLink& Mock() const { return *MockLink; }

	void ScriptNextShot(bool bLegal, const FString& Reason, bool bGameOver = false, const FString& Winner = FString());
	void LoseNextShot() { bLoseNextShot = true; }
	void SetStateFilter(TFunction<void(FPtState&)> InFilter) { StateFilter = MoveTemp(InFilter); }

	// IPtLink
	virtual FString GetName() const override { return TEXT("mock"); }
	virtual void Connect(const FPtLinkOptions& Options) override { MockLink->Connect(Options); }
	virtual void Disconnect() override { MockLink->Disconnect(); }
	virtual EPtLinkStatus GetStatus() const override { return MockLink->GetStatus(); }
	virtual const FPtLinkOptions& GetOptions() const override { return MockLink->GetOptions(); }
	virtual const TOptional<FPtWelcome>& GetWelcome() const override { return MockLink->GetWelcome(); }
	virtual bool IsServerReady() const override { return MockLink->IsServerReady(); }
	virtual const TOptional<FPtState>& GetLastState() const override { return LastState; }
	virtual const FPtError& GetLastError() const override { return MockLink->GetLastError(); }
	virtual void NewGame(const FPtNewGame& Request, FPtOnStateReply OnReply) override;
	virtual void PlaceCueBall(const FPtPlaceCueBall& Request, FPtOnPlaceCueBallReply OnReply) override
	{
		MockLink->PlaceCueBall(Request, MoveTemp(OnReply));
	}
	virtual void CallShot(const FPtCallShot& Request, FPtOnCallShotReply OnReply) override
	{
		MockLink->CallShot(Request, MoveTemp(OnReply));
	}
	virtual void Shoot(const FPtShoot& Request, FPtOnShotReply OnReply) override;
	virtual void Replay(int32 ShotIndex, FPtOnShotReply OnReply) override;
	virtual void AnswerShow(int64 RequestId) override { MockLink->AnswerShow(RequestId); }
	virtual void AnswerRenderFrames(int64 RequestId, const TArray<TArray<uint8>>& ImageFrames, bool bMore) override
	{
		MockLink->AnswerRenderFrames(RequestId, ImageFrames, bMore);
	}
	virtual void AnswerError(int64 RequestId, const FString& Code, const FString& Message) override
	{
		MockLink->AnswerError(RequestId, Code, Message);
	}

private:
	struct FShotScript
	{
		bool bLegal = true;
		FString Reason;
		bool bGameOver = false;
		FString Winner;
	};

	void RelayStatus(EPtLinkStatus Status) { OnStatusChanged.Broadcast(Status); }
	void RelayReady() { OnServerReady.Broadcast(); }
	void RelayError(const FPtError& Error) { OnError.Broadcast(Error); }
	void RelayState(const FPtState& State);
	void Filter(FPtState& State) const;
	static void ApplyScript(const FShotScript& Script, FPtShotData& Shot);

	TSharedRef<FPtMockLink> MockLink;
	TOptional<FPtState> LastState;
	TFunction<void(FPtState&)> StateFilter;
	TOptional<FShotScript> NextShot;
	/** The scripts of the shots played, by shot index, so that replays carry them too. */
	TMap<int32, FShotScript> Played;
	/** Game over and its winner, applied to every state after the shot that ended the game. */
	TOptional<FShotScript> GameOver;
	bool bLoseNextShot = false;
	int32 StatesToDrop = 0;
};

#endif // WITH_DEV_AUTOMATION_TESTS
