// Mock (shared, owner: the integrator). A link without Python for wave C: it answers
// from canned data, so every package builds and tests without the server.
//
// Data (from PtLaunch::GetFixtureDir(), default <repo>/ue/fixtures/):
//   protocol/mock_game.json   the server's real welcome, and per game type a real state
//                             whose balls are the start of that game type's golden shot
//                             (ue/tools/make_protocol_samples.py writes it)
//   <name>.json, <name>.pttr  the golden shots of A3
//
// Game mode: new_game answers the canned state of the game type (players and settings
// from the request); shoot answers that game type's golden shot whatever the stroke (the
// stroke is echoed in shot.cue), then a state event with the balls back at the shot's
// start, so the next shot's trajectory matches the state again; replay answers an earlier
// shot; place_cue_ball and call_shot are checked roughly like the server does.
// Viewer and export mode: SimulateShow / SimulateRenderFrames fire the requests Python
// would send, and the answers are recorded for tests.
//
// Answers and events are queued and delivered on the next core tick, or by Flush() in
// tests (SetAutoFlush(false) for full control). Game thread only.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/PtLink.h"

class POOLTOOLUE_API FPtMockLink : public IPtLink
{
public:
	FPtMockLink();
	virtual ~FPtMockLink() override;

	// IPtLink
	virtual FString GetName() const override { return TEXT("mock"); }
	virtual void Connect(const FPtLinkOptions& Options) override;
	virtual void Disconnect() override;
	virtual EPtLinkStatus GetStatus() const override { return Status; }
	virtual const FPtLinkOptions& GetOptions() const override { return Options; }
	virtual const TOptional<FPtWelcome>& GetWelcome() const override { return Welcome; }
	virtual bool IsServerReady() const override { return Status == EPtLinkStatus::Connected; }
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

	// -- Controls for tests and development ----------------------------------------------

	/** True (default): queued answers go out on the next core tick. False: only Flush() delivers. */
	void SetAutoFlush(bool bAuto) { bAutoFlush = bAuto; }

	/** Deliver every queued answer and event now (also those queued while delivering). Returns how many. */
	int32 Flush();

	/** Answers and events waiting for delivery. */
	int32 NumPending() const { return Pending.Num(); }

	/**
	 * After Connect in viewer mode, send show with every fixture shot; in export mode,
	 * send render_frames for pool_pot (230 x 144, 30 fps). Set by UPtLinkSubsystem for
	 * -PtMock, so -PtMock -PtMode=viewer shows the fixtures.
	 */
	void SetAutoRequest(bool bAuto) { bAutoRequest = bAuto; }

	/** Make the current state report ball in hand: NONE, ANYWHERE, BEHIND_LINE or SEMICIRCLE (sends a state event). */
	void SetBallInHand(const FString& Mode);

	/** Make the current state require a call before shoot (sends a state event). */
	void SetCallShotRequired(bool bRequired);

	/** The next request is answered with this error instead. */
	void FailNextRequest(const FString& Code, const FString& Message);

	/** The connection breaks: status Lost, pending requests fail with Disconnected. */
	void SimulateConnectionLoss();

	/** Viewer mode: fire OnShowRequest with these fixture shots (empty: all). Returns the request id, or 0 on failure. */
	int64 SimulateShow(const TArray<FString>& FixtureNames = TArray<FString>(), bool bParallel = false,
		const FString& Title = TEXT("mock"));

	/** Export mode: fire OnRenderFramesRequest for this fixture shot. Returns the request id, or 0 on failure. */
	int64 SimulateRenderFrames(const FString& FixtureName, int32 Width, int32 Height, double Fps, bool bGray = false);

	/** The golden shots in the fixture folder (pool_pot, threecushion_spin, ...). */
	TArray<FString> GetFixtureNames() const;

	/** Read one golden shot: <name>.json (a shot message) and <name>.pttr. */
	static bool LoadFixtureShot(const FString& Name, FPtShotData& Out, FString& OutError);

	/** An answer the client gave to a simulated request. */
	struct FAnswer
	{
		int64 RequestId = 0;
		/** "ack", "frames" or "error". */
		FString Type;
		int32 FrameCount = 0;
		bool bMore = false;
		FString ErrorCode;
	};

	const TArray<FAnswer>& GetAnswers() const { return Answers; }

	/** Every image frame received through AnswerRenderFrames, in order. */
	const TArray<TArray<uint8>>& GetReceivedFrames() const { return ReceivedFrames; }

	/** Every shoot request received, in order. */
	const TArray<FPtShoot>& GetShootRequests() const { return ShootRequests; }

	/** Set the server's movable balls (unset: every ball, as in free play) and send a state. */
	void SetMovable(const TOptional<TArray<FString>>& Movable);

	/** The game as the mock server has it now (unset before new_game); balls placed by place_cue_ball included. */
	const TOptional<FPtState>& GetServerState() const { return ServerState; }

private:
	bool Tick(float DeltaTime);
	void Queue(TFunction<void()> Action);
	/** Queue the answer to a request; Fail delivers it as an error instead (a connection loss, wave D). */
	void QueueAnswer(TFunction<void()> Action, TFunction<void(const FString& /*Code*/, const FString& /*Message*/)> Fail);
	void SetStatus(EPtLinkStatus NewStatus);
	bool LoadGameData(FString& OutError);
	/** Request checks shared by every game-mode request; returns false and queues the error answer. */
	template <class TReply>
	bool CheckGameRequest(const TFunction<void(const TPtReply<TReply>&)>& OnReply, bool bNeedsGame);
	void QueueStateEvent();
	FPtState StateAtShotStart() const;
	/** Set up the server side of a game: canned state, its golden shot, no shots played. */
	bool StartGame(const FPtNewGame& Request, FPtState& OutState, FString& OutError);
	/** A golden shot as show and render_frames carry it: with table and balls. */
	bool LoadSceneShot(const FString& Name, int32 Index, FPtShotData& Out, FString& OutError) const;

	EPtLinkStatus Status = EPtLinkStatus::Disconnected;
	FPtLinkOptions Options;
	TOptional<FPtWelcome> Welcome;
	TOptional<FPtState> LastState;
	FPtError LastError;

	/** From mock_game.json. */
	TOptional<FPtWelcome> CannedWelcome;
	TMap<FString, FPtState> CannedStates;
	TMap<FString, FString> CannedShotNames;

	/** The server side of the running game: its state (without table), table, canned shot, shots played. */
	TOptional<FPtState> ServerState;
	FPtTableGeometry TableGeometry;
	FString GameType;
	FPtShotData GameShot;
	TArray<FPtShotData> Played;
	TArray<FPtShoot> ShootRequests;

	TOptional<FPtError> NextFailure;
	struct FPending
	{
		TFunction<void()> Action;
		/** Set for the answer to a request: SimulateConnectionLoss fails it with Disconnected. */
		TFunction<void(const FString&, const FString&)> Fail;
	};
	TArray<FPending> Pending;
	bool bAutoFlush = true;
	bool bAutoRequest = false;
	int64 NextRequestId = 1;
	TArray<FAnswer> Answers;
	TArray<TArray<uint8>> ReceivedFrames;
	FTSTicker::FDelegateHandle TickerHandle;
	/** Guards queued lambdas against a deleted link. */
	TSharedRef<bool> Alive = MakeShared<bool>(true);
};
