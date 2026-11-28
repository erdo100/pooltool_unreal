// Owner: C9 (game flow). B1 wrote the stub; the class name is frozen (Config/DefaultEngine.ini
// makes it the global default game mode). Its default classes: APtPlayerController (C8), no
// pawn.
//
// StartPlay hands the world to the game flow (UPtGameFlowSubsystem::BeginFlow) with the
// link of UPtLinkSubsystem, in every mode (-PtMode=game|viewer|export). Game mode then shows
// the main menu and pauses when the window loses focus. Two exceptions:
//   -PtDemo=<Area> of another package in game mode: the flow stays off, so that demo's
//     scene is not covered by the main menu (ue_port/WAVE_C.md, section 7);
//   -PtDemo=Game: a game starts at once without the menu (the type from -PtGameType=, else
//     the user settings), and "[Game] demo ready" is logged at its first aim.
// Wave D: -PtAutoplay=<n> [-PtAutoplayDelay=<s>] [-PtAutoplayQuit] plays n strokes without a
// person (UPtGameFlowSubsystem::StartAutoplay); without -PtDemo=Game it starts the game from
// the main menu's setup page (-PtGameType= chooses the type there).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include "PtGameMode.generated.h"

UCLASS()
class POOLTOOLUE_API APtGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	APtGameMode();

	// AGameModeBase
	virtual void StartPlay() override;
};
