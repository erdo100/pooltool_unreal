// Owner: C9 (game flow). B1 wrote this stub; the public API below is frozen for wave C (C5,
// C6, C7, C8, C11, C12 follow the phase). C9 implements the state machine for all five
// game types: menu -> new_game -> (ball in hand | call shot | pick ball)? -> aim -> shoot
// -> watch -> next state ... -> game over; pause when the window loses focus; reconnect
// after a lost link (status Lost) by waiting for C1's resume.
//
// Game mode only: in viewer and export mode the phase is Viewer or Export and C13/C14 run.
//
// How the flow works (C9):
//   - APtGameMode::StartPlay calls BeginFlow with the link of UPtLinkSubsystem; tests call
//     it with a FPtMockLink. BeginFlow binds the link's events (status, state, error), and
//     in game mode C7's menu events, C8's input events, C11's and C12's results and C2's
//     end of playback.
//   - The phase is derived from what the flow knows (in a game, waiting for new_game, a
//     shot in flight or playing, the latest state, what the player did this turn) by one
//     function, and every change runs the leave and enter steps of the phases involved:
//     input mode (C8), camera mode (C5), cue (C4), HUD (C6), C11 Begin/End, C12
//     Begin/End, menus (C7). Pausing keeps the underlying phase entered (C11/C12 stay
//     active, playback is paused) and only shows the pause menu.
//   - A state is applied (balls synced, HUD, OnStateChanged) at once, except while a shot
//     is in flight or playing: then it waits until the shot finished playing, so that
//     balls, score and messages change together.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/PtLink.h"
#include "Core/PtTypes.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtGameFlowSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FPtOnPhaseChanged, EPtGamePhase /*Old*/, EPtGamePhase /*New*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnGameState, const FPtState& /*State*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnShotPlayed, const FPtShotData& /*Shot*/);

/** How an autoplay ended (wave E): bFinished once it ended, bOk when it played its shots or the game ended. */
struct FPtAutoplayResult
{
	bool bFinished = false;
	bool bOk = false;
	int32 ShotsPlayed = 0;
	int32 Fouls = 0;
	int32 Placements = 0;
	int32 Calls = 0;
	int32 Picks = 0;
	FString Why;
};

UCLASS()
class POOLTOOLUE_API UPtGameFlowSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	EPtGamePhase GetPhase() const;

	/** The latest game state from the server, unset before the first new_game. */
	const TOptional<FPtState>& GetState() const;

	/** Start a game (from the setup menu): new_game, table, balls, first phase. */
	void StartGame(const FPtNewGame& Request);

	/** Send the stroke (Aim phase): shoot, then watch the shot. */
	void Shoot(const FPtStroke& Stroke);

	/** The ball in hand (C11) or the call (C12) is done; go on to the next phase. */
	void FinishPhase(EPtGamePhase Finished);

	void SetPaused(bool bPaused);
	bool IsPaused() const;

	/** Back to the main menu (ends the game on this side). */
	void QuitToMenu();

	FPtOnPhaseChanged OnPhaseChanged;
	/** Every new state (after new_game and after each shot). */
	FPtOnGameState OnStateChanged;
	/** A shot came back and starts playing. */
	FPtOnShotPlayed OnShotPlayed;

	// -- Added by C9 (not part of B1's frozen API) ----------------------------------------

	/**
	 * Wire the flow to this link (and, in game mode, to C2, C7, C8, C11, C12) and enter
	 * the first phase: Menu with the main menu in game mode, Viewer or Export otherwise.
	 * APtGameMode::StartPlay calls it; tests call it with a mock link.
	 */
	void BeginFlow(TSharedRef<IPtLink> InLink, EPtMode InMode);

	/** Unbind everything and forget the game (Deinitialize calls it). Calls no other package. */
	void EndFlow();

	bool IsFlowRunning() const { return bFlowRunning; }

	/** Pause when the window loses focus: binds Slate's activation event (APtGameMode, game mode). */
	void WatchWindowFocus();

	/** The window gained or lost focus. Losing it pauses a running game; gaining it changes nothing. */
	void NotifyWindowFocus(bool bHasFocus);

	/** -PtDemo=Game: start this game at once (no menu) and log "[Game] demo ready" at the first aim. */
	void StartDemo(const FPtNewGame& Request);

	/** The ball the next stroke strikes: the one picked this turn (C12), else state.cue_ball. */
	FString GetCueBallId() const;

	/** The shot being watched (a shot or a replay); unset otherwise. */
	const TOptional<FPtShotData>& GetWatchedShot() const { return WatchedShot; }

	/** The result of the latest shot played in this game (also after a lost-and-replayed shot). */
	const TOptional<FPtShotResult>& GetLastResult() const { return LastResult; }

	/** The message C9 last gave the HUD (foul, game over, connection, errors); empty: none. */
	const FString& GetMessage() const { return Message; }

	/** "Aiming", "Watching", ... for logs and tests. */
	static FString PhaseName(EPtGamePhase InPhase);

	// -- Added in wave D (integration) -------------------------------------------------------

	/**
	 * Play Shots strokes without a person (-PtAutoplay=<n>, APtGameMode): in every phase
	 * that waits for the player, after DelaySeconds, place the ball in hand where C11 put
	 * it (C11 Confirm), call the first candidate ball into its nearest pocket (C12 HoverAt
	 * and Confirm), pick the first cueable ball, or shoot: shots 1, 4, 7, ... aim away from
	 * every ball (a foul in the pocket games), the others at a legal target. Logs
	 * "[Game] autoplay shot <k>: ..." for each shot played, "[Game] autoplay snapshot: ..."
	 * once during each shot and at the end (for screenshot.ps1 -EachLog), and
	 * "[Game] autoplay done: ..." when the shots are played or the game is over. bQuit
	 * ends the game then.
	 */
	void StartAutoplay(int32 Shots, float DelaySeconds = 1.0f, bool bQuit = false);

	/** Whether an autoplay runs. */
	bool IsAutoplaying() const { return bAutoplay; }

	/** How the last autoplay ended (wave E). */
	const FPtAutoplayResult& GetAutoplayResult() const { return AutoplayResult; }

	/** Tests: one step of the autoplay's ticker (which runs on the core ticker in the game). */
	void TickAutoplayForTests(float DeltaSeconds) { AutoplayTick(DeltaSeconds); }

	// USubsystem
	virtual void Deinitialize() override;

private:
	// -- The phase ---------------------------------------------------------------------
	EPtGamePhase ComputePhase() const;
	void Refresh();
	void EnterPhase(EPtGamePhase InPhase);
	void ExitPhase(EPtGamePhase InPhase);
	void EnterPause();
	void ExitPause();
	void ApplyInputMode(EPtGamePhase InPhase);
	static bool IsGamePhase(EPtGamePhase InPhase);

	bool NeedsBallInHand() const;
	bool NeedsCall() const;
	bool NeedsPick() const;
	bool IsCueBallOnTable() const;
	bool GetCueBallPose(FVector& OutLocation, double& OutRadiusCm) const;
	void PrepareStroke();

	// -- Game data ---------------------------------------------------------------------
	void ResetGame();
	void SendNewGame();
	void ApplyState(const FPtState& NewState, bool bAfterShot);
	void QueueState(const FPtState& NewState, bool bAfterShot);
	void HideCue();
	void SetMessage(const FString& Text);
	void AddLog(const FString& Line);

	// -- Shots and replays ---------------------------------------------------------------
	void TryStartWatching();
	void WatchShot(const FPtShotData& Shot);
	void FinishWatching();
	void SkipWatching();
	void RequestReplay(int32 ShotIndex, bool bAsPlayedShot);
	int32 GetLatestShotIndex() const;
	void StartStrikeTimeout();
	void StopStrikeTimeout();

	// -- Handlers ------------------------------------------------------------------------
	void HandleNewGameReply(int32 InGeneration, const TPtReply<FPtState>& Reply);
	void HandleShotReply(int32 InGeneration, const TPtReply<FPtShotData>& Reply);
	void HandleReplayReply(int32 InGeneration, bool bAsPlayedShot, const TPtReply<FPtShotData>& Reply);
	void HandleStrikeContact(int32 InGeneration, int32 InStrike);
	void HandleStrikeTimeout(int32 InGeneration, int32 InStrike);
	void HandleLinkStatus(EPtLinkStatus Status);
	void HandleLinkState(const FPtState& NewState);
	void HandleResumedState(const FPtState& NewState);
	void HandleLinkError(const FPtError& Error);
	void GiveUpGame(const FString& Reason);

	void HandleMenuStartGame(const FPtNewGame& Request);
	void HandleMenuResume();
	void HandleMenuQuitToMenu();
	void HandleMenuQuitGame();

	void HandleStrokeChanged(const FPtStroke& Stroke);
	void HandleShootRequested(const FPtStroke& Stroke);
	void HandleConfirm();
	void HandleCancel();
	void HandleNextShot();
	void HandlePreviousShot();
	void HandleTogglePlaybackPause();
	void HandleRewind();
	void HandleFaster();
	void HandleSlower();
	void HandleToggleHelp();

	void HandleBallPlaced(const FPtPlaceCueBallAck& Ack);
	void HandleBallInHandFinished();
	void HandleShotCalled(const FString& Ball, const FString& Pocket);
	void HandleCueBallPicked(const FString& Ball);
	void HandlePlaybackFinished();
	void HandleWindowActivation(const bool bActive);

	// Wave D: C8's added events, C12's back-out, the carom look, the menu's notice.
	void HandleRequestBallInHand();
	void HandleRequestCallShot();
	void HandleRequestPickBall();
	void HandleRequestLeave();
	void HandleRequestAim();
	void HandleScrub(double PlaybackSeconds);
	void HandleCueVisibilityChanged(bool bVisible);
	void HandleStrokeDraw(double DrawBackCm);
	void HandleCallShotBackOut();
	/** Message for the main menu (C7's notice), since the HUD is hidden there. */
	void NoteForMenu(const FString& Text);

	// Wave D: autoplay (PtGameAutoplay.cpp).
	bool AutoplayTick(float DeltaTime);
	void AutoplayAct(EPtGamePhase InPhase, int32 Attempt);
	void AutoplayShoot();
	void AutoplayPlaceBall(int32 Attempt);
	void AutoplayCallShot();
	void AutoplayPickBall();
	void AutoplayShotPlayed(const FPtShotData& Shot);
	void FinishAutoplay(const FString& Why);
	void StopAutoplay();

	void BindPackages();
	void UnbindPackages();

	template <class T>
	T* Sub() const;

	// -- State -------------------------------------------------------------------------
	/** The phase reported by GetPhase (Paused while paused). */
	EPtGamePhase Phase = EPtGamePhase::None;
	TOptional<FPtState> State;
	bool bPaused = false;

	/** The phase whose enter steps are in effect (never Paused). */
	EPtGamePhase EnteredPhase = EPtGamePhase::None;
	bool bRefreshing = false;
	bool bRefreshAgain = false;

	TSharedPtr<IPtLink> Link;
	EPtMode Mode = EPtMode::Game;
	bool bFlowRunning = false;
	bool bPackagesBound = false;
	bool bWatchingFocus = false;
	/** Increases with every new game and quit; callbacks of an older game are dropped. */
	int32 Generation = 0;

	// Game
	bool bInGame = false;
	TOptional<FPtNewGame> NewGameRequest;
	bool bAwaitingNewGame = false;
	bool bNewGameWaitsForLink = false;
	/** The new_game answer was applied from the callback; its copy as OnState is dropped once. */
	bool bSkipNewGameState = false;
	bool bLinkLost = false;

	// Turn (what the player did since the latest state asked)
	bool bBallInHandDone = false;
	bool bCallDone = false;
	bool bPickDone = false;
	FString PickedCueBall;

	// Shots
	bool bShotInFlight = false;
	bool bAwaitingShotState = false;
	bool bStrikeContact = false;
	/** Counts strikes: C4 reports a still running strike's contact when the next begins. */
	int32 StrikeSerial = 0;
	bool bShotLostInFlight = false;
	int32 ShotNumberAtShoot = 0;
	TOptional<FPtShotData> PendingShot;
	TOptional<FPtShotData> WatchedShot;
	bool bWatching = false;
	bool bReplayInFlight = false;
	TOptional<FPtState> PendingState;
	bool bPendingStateAfterShot = false;
	TOptional<FPtShotResult> LastResult;
	bool bPlaybackPausedByPlayer = false;
	FTSTicker::FDelegateHandle StrikeTimeoutHandle;

	// Cue, HUD and demo
	/** C9 posed the cue (C4 SetStroke) and has not hidden it since. */
	bool bCueShown = false;
	FString Message;
	bool bHelpVisible = false;
	bool bDemo = false;
	bool bDemoReadyLogged = false;

	// Wave D
	/** c pressed in Aim: choose the call again although one is made (C8's OnRequestCallShot). */
	bool bCallRequested = false;

	// Autoplay
	bool bAutoplay = false;
	bool bAutoplayQuit = false;
	int32 AutoplayShots = 0;
	float AutoplayDelay = 1.0f;
	int32 AutoplayShotsSent = 0;
	int32 AutoplayShotsPlayed = 0;
	int32 AutoplayFouls = 0;
	int32 AutoplayPlacements = 0;
	int32 AutoplayCalls = 0;
	int32 AutoplayPicks = 0;
	int32 AutoplayPotted = 0;
	/** The phase the autoplay saw last, how long it lasted and how often the autoplay acted in it. */
	EPtGamePhase AutoplayPhase = EPtGamePhase::None;
	double AutoplayPhaseSeconds = 0.0;
	/** "[Game] autoplay snapshot" lines logged (screenshot.ps1 -EachLog counts them). */
	int32 AutoplaySnapshots = 0;
	int32 AutoplayAttempts = 0;
	bool bAutoplaySnapshotThisShot = false;
	double AutoplayStartSeconds = 0.0;
	FTSTicker::FDelegateHandle AutoplayHandle;
	FDelegateHandle AutoplayShotHandle;
	FPtAutoplayResult AutoplayResult;
};
