// Owner: C7 (menus and settings). B1 wrote the first version; the public API B1 declared
// (the Show*/CloseMenus/IsMenuOpen functions and the four delegates) is frozen for wave C
// (C9 opens menus and listens to them). C7 added the members after it.
//
// Menus are UMG widgets built in C++ (no widget assets) after ue/mockups: main menu, game
// setup (game types and tables from the welcome and welcome.game_defaults; no pocket game on
// a table without pockets), settings, pause menu. Keyboard and mouse: up and down move the
// highlight, enter or a click chooses, left and right change a choice, Escape goes back, n
// starts a new game in the main menu.
//
// Who does what: the menus only ask. C9 listens to OnStartGame (the request is ready to
// send), OnResume, OnQuitToMenu and OnQuitGame, and calls Show*/CloseMenus itself. Without a
// listener on OnQuitGame the menu asks the engine to exit.
//
// Demo: -PtDemo=Menu [-PtDemoPage=main|setup|settings|pause] shows a page over the level.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/PtLink.h"
#include "Core/PtProtocol.h"
#include "Menu/PtGameSetupModel.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtMenuSubsystem.generated.h"

class UPtMenuWidget;
class UPtUserSettings;

DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnStartGame, const FPtNewGame& /*Request*/);
DECLARE_MULTICAST_DELEGATE(FPtOnMenuEvent);

/** The pages of the menu. */
enum class EPtMenuPage : uint8
{
	None,
	Main,
	Setup,
	Settings,
	Pause,
};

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

	// -- Added by C7 --------------------------------------------------------------------

	/** The page shown now (None when closed). */
	EPtMenuPage GetCurrentPage() const { return bOpen ? CurrentPage : EPtMenuPage::None; }

	/** The page the Back button and Escape lead to (None: nothing, Escape resumes or quits). */
	EPtMenuPage GetBackPage() const;

	/** The offers of the server (game types, tables) the setup page shows. */
	const FPtGameSetupModel& GetSetupModel() const { return SetupModel; }

	/** The settings object of the game, or a transient one where the engine has none (tests). */
	UPtUserSettings* GetSettings();

	/** Take the game types and tables from this link's welcome now and whenever it changes. Normally the game's link. */
	void UseLink(TSharedPtr<IPtLink> Link);

	/** The welcome arrived (or changed): the setup page offers it. UseLink calls this. */
	void SetWelcome(const FPtWelcome& Welcome);

	/** Whether a game can start with the current choices; Why says what is missing. */
	bool CanStartGame(FString& Why) const;

	/** Start with the current choices: OnStartGame fires with the request and the menu closes. False (and Why) when it cannot start. */
	bool StartGame(FString& Why);

	/** Escape or Back: to the page before, or resume/quit from the first page. */
	void GoBack();

	/** Go to a page from inside the menus (a button); Back then returns to the page left. */
	void NavigateTo(EPtMenuPage Page);

	/** Menu button actions (also callable from tests). */
	void RequestResume();
	void RequestQuitToMenu();
	void RequestQuitGame();

	/** A gameplay or graphics value changed in a page: apply it to the engine and the scene, and save. */
	void SettingsChanged(bool bGraphicsOrScene);

	/** Window mode or vsync changed in the settings page: apply them to the window and save. */
	void DisplayChanged();

	/** Hide or show floor, room, table and lighting as the settings say (idempotent). */
	static void ApplySceneSettings(UWorld* World, const UPtUserSettings& Settings);

	/** Whether Show* creates widgets (default; tests that look at the state only turn it off). */
	void SetWidgetsEnabled(bool bEnabled) { bWidgetsEnabled = bEnabled; }

	/** Tests: use this settings object instead of the engine's, and neither save it nor apply graphics to the engine. */
	void SetSettingsForTest(UPtUserSettings* Settings)
	{
		SettingsOverride = Settings;
		bSaveSettings = Settings == nullptr;
		bApplyToEngine = Settings == nullptr;
	}

	/** Whether changes are saved (false with SetSettingsForTest): the audio rows pass it to PtAudio's setters. */
	bool ShouldSaveSettings() const { return bSaveSettings; }

	/** Build the open page again (the offers or the choices changed); the focused row stays. */
	void RefreshPage();

	/**
	 * Added in wave D: a line the main menu shows under its title, e.g. why a game could not
	 * start or was lost (C9's GetMessage, since the HUD is hidden in the menu). Empty hides it.
	 */
	void SetNotice(const FString& Text);
	const FString& GetNotice() const { return Notice; }

	/** The widget of the open page (null when closed or when widgets are off). */
	UPtMenuWidget* GetWidget() const { return Widget; }

	// USubsystem, UWorldSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	void Open(EPtMenuPage Page, EPtMenuPage ComingFrom);
	FString Notice;
	void CreateWidgetIfNeeded();
	void RemoveWidget();
	void OnLinkStatus(EPtLinkStatus Status);
	void OnActorSpawned(AActor* Actor);
	void RunDemo(UWorld& InWorld, const FString& Page);
	bool TickDemo(float DeltaTime);

	bool bOpen = false;
	bool bWidgetsEnabled = true;
	EPtMenuPage CurrentPage = EPtMenuPage::None;
	/** The page the menu was left from by a button (Back goes there); None when opened from outside. */
	EPtMenuPage PreviousPage = EPtMenuPage::None;

	UPROPERTY(Transient)
	TObjectPtr<UPtMenuWidget> Widget;

	UPROPERTY(Transient)
	TObjectPtr<UPtUserSettings> FallbackSettings;

	UPROPERTY(Transient)
	TObjectPtr<UPtUserSettings> SettingsOverride;

	FPtGameSetupModel SetupModel;
	TWeakPtr<IPtLink> LinkUsed;
	FDelegateHandle LinkStatusHandle;
	FDelegateHandle ActorSpawnedHandle;
	FTSTicker::FDelegateHandle DemoTicker;

	bool bCursorWasShown = false;
	bool bInputTaken = false;
	bool bSaveSettings = true;
	bool bApplyToEngine = true;
	FString DemoPage;
	double DemoWaited = 0.0;
	int32 DemoTicks = 0;
};
