// Owner: C7 (menus and settings). B1 wrote this stub; the public API below is frozen for
// wave C (C9 opens menus and listens to them). C7 builds the menus in C++ (UMG) after
// ue/mockups: main menu, game setup (game types and tables from the welcome, defaults
// from welcome.game_defaults; no pocket game on a table without pockets), settings,
// pause menu.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtMenuSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnStartGame, const FPtNewGame& /*Request*/);
DECLARE_MULTICAST_DELEGATE(FPtOnMenuEvent);

UCLASS()
class POOLTOOLUE_API UPtMenuSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void ShowMainMenu();
	void ShowGameSetup();
	void ShowSettings();
	void ShowPauseMenu();
	void CloseMenus();
	bool IsMenuOpen() const;

	/** The player started a game from the setup menu. */
	FPtOnStartGame OnStartGame;
	/** Resume from the pause menu. */
	FPtOnMenuEvent OnResume;
	/** Back to the main menu from a running game. */
	FPtOnMenuEvent OnQuitToMenu;
	/** Quit the program. */
	FPtOnMenuEvent OnQuitGame;

private:
	bool bOpen = false;
};
