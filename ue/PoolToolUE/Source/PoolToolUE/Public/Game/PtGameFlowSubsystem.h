// Owner: C9 (game flow). B1 wrote this stub; the public API below is frozen for wave C (C5,
// C6, C7, C8, C11, C12 follow the phase). C9 implements the state machine for all five
// game types: menu -> new_game -> (ball in hand | call shot | pick ball)? -> aim -> shoot
// -> watch -> next state ... -> game over; pause when the window loses focus; reconnect
// after a lost link (status Lost) by waiting for C1's resume.
//
// Game mode only: in viewer and export mode the phase is Viewer or Export and C13/C14 run.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Core/PtTypes.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtGameFlowSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FPtOnPhaseChanged, EPtGamePhase /*Old*/, EPtGamePhase /*New*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnGameState, const FPtState& /*State*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnShotPlayed, const FPtShotData& /*Shot*/);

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

private:
	EPtGamePhase Phase = EPtGamePhase::None;
	TOptional<FPtState> State;
	bool bPaused = false;
};
