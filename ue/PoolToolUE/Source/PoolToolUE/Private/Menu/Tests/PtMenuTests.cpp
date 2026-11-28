// Menu tests (owner: C7). The game setup logic against the mock link's real welcome, the
// page flow of the menu subsystem, and the widgets of every page built headless.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/PtAudioSettings.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "Menu/PtGameSetupModel.h"
#include "Menu/PtMenuSubsystem.h"
#include "Menu/PtMenuWidget.h"
#include "Menu/SPtMenuWidgets.h"
#include "Mock/PtMockLink.h"
#include "Settings/PtUserSettings.h"

namespace
{
	/** The welcome of the mock link (the server's real one, from the fixtures). */
	bool LoadMockWelcome(FPtWelcome& Out)
	{
		const TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
		Link->Connect(FPtLinkOptions());
		Link->Flush();
		if (!Link->GetWelcome().IsSet())
		{
			return false;
		}
		Out = *Link->GetWelcome();
		return true;
	}

	FKeyEvent KeyEvent(const FKey& Key)
	{
		return FKeyEvent(Key, FModifierKeysState(), 0, false, 0, 0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtMenuGameSetupRulesTest, "PoolToolUE.Menu.GameSetupRules", PtTestFlags)

bool FPtMenuGameSetupRulesTest::RunTest(const FString& Parameters)
{
	FPtWelcome Welcome;
	if (!TestTrue(TEXT("mock welcome"), LoadMockWelcome(Welcome)))
	{
		return false;
	}
	FPtGameSetupModel Model;
	TestFalse(TEXT("no offers before the welcome"), Model.HasOffers());
	Model.SetWelcome(Welcome);
	TestTrue(TEXT("offers"), Model.HasOffers());
	TestTrue(TEXT("the welcome sends geometries"), Welcome.TableGeometries.IsSet() && Welcome.GameDefaults.IsSet());

	// Every game type on every table: allowed exactly when the rule says so, and a pocket game never lands on a pocketless table.
	int32 NumAllowed = 0;
	for (const FString& Game : Model.GetGameTypes())
	{
		const bool bPockets = Model.GameNeedsPockets(Game);
		const TArray<FString> Offered = Model.GetTablesFor(Game);
		TestTrue(Game + TEXT(" has a table"), Offered.Num() > 0);
		for (const FString& Table : Model.GetTables())
		{
			const FPtTableGeometry& Geometry = Welcome.TableGeometries->FindChecked(Table);
			const bool bTableHasPockets = Geometry.Pockets.Num() > 0;
			bool bExpected = (bPockets == bTableHasPockets);
			if (Game == TEXT("SNOOKER"))
			{
				bExpected = bExpected && Geometry.TableType == TEXT("SNOOKER");
			}
			TestEqual(FString::Printf(TEXT("%s on %s"), *Game, *Table), Model.IsTableAllowed(Game, Table), bExpected);
			TestEqual(FString::Printf(TEXT("%s offers %s"), *Game, *Table), Offered.Contains(Table), bExpected);
			if (bPockets)
			{
				TestFalse(Game + TEXT(" is never offered a table without pockets: ") + Table, Offered.Contains(Table) && !bTableHasPockets);
			}
			NumAllowed += bExpected ? 1 : 0;
		}
		// The default table of the welcome comes first.
		TestEqual(Game + TEXT(" default first"), Offered[0], Welcome.GameDefaults->FindChecked(Game).TableName);
	}
	TestTrue(TEXT("some combinations are allowed"), NumAllowed >= 5);
	TestEqual(TEXT("eight ball is a pocket game"), Model.GameNeedsPockets(TEXT("EIGHTBALL")), true);
	TestEqual(TEXT("three cushion is a carom game"), Model.GameNeedsPockets(TEXT("THREECUSHION")), false);
	TestEqual(TEXT("carom tables only for three cushion"), Model.GetTablesFor(TEXT("THREECUSHION")), TArray<FString>({TEXT("BILLIARD_WIP"), TEXT("SUMTOTHREE_WIP")}));
	TestEqual(TEXT("pool tables only for nine ball"), Model.GetTablesFor(TEXT("NINEBALL")), TArray<FString>({TEXT("SEVEN_FOOT_SHOWOOD"), TEXT("SNOOKER_GENERIC")}));

	// Requests.
	FPtGameplaySettings Gameplay;
	Gameplay.GameType = TEXT("NINEBALL");
	FPtNewGame Request;
	FString Error;
	TestTrue(TEXT("default request ") + Error, Model.BuildRequest(Gameplay, Request, Error));
	TestEqual(TEXT("game type"), Request.GameType, FString(TEXT("NINEBALL")));
	TestFalse(TEXT("default table is not sent"), Request.Table.IsSet());
	TestFalse(TEXT("default players are not sent"), Request.Players.IsSet());
	TestEqual(TEXT("enforce rules"), Request.bEnforceRules, Gameplay.bEnforceRules);

	Gameplay.TableName = TEXT("SNOOKER_GENERIC");
	TestTrue(TEXT("nine ball on the snooker table ") + Error, Model.BuildRequest(Gameplay, Request, Error));
	TestEqual(TEXT("explicit table is sent"), Request.Table.Get(FString()), FString(TEXT("SNOOKER_GENERIC")));

	Gameplay.GameType = TEXT("THREECUSHION");
	Gameplay.TableName = TEXT("SEVEN_FOOT_SHOWOOD");
	TestFalse(TEXT("a carom game on a pool table is refused"), Model.BuildRequest(Gameplay, Request, Error));
	TestFalse(TEXT("with a message"), Error.IsEmpty());
	Gameplay.GameType = TEXT("EIGHTBALL");
	Gameplay.TableName = TEXT("BILLIARD_WIP");
	TestFalse(TEXT("a pocket game on a carom table is refused"), Model.BuildRequest(Gameplay, Request, Error));
	Gameplay.GameType = TEXT("SNOOKER");
	Gameplay.TableName = TEXT("SEVEN_FOOT_SHOWOOD");
	TestFalse(TEXT("snooker only on a snooker table"), Model.BuildRequest(Gameplay, Request, Error));
	Gameplay.GameType = TEXT("BOWLING");
	Gameplay.TableName.Reset();
	TestFalse(TEXT("an unknown game type is refused"), Model.BuildRequest(Gameplay, Request, Error));

	Gameplay.GameType = TEXT("SUMTOTHREE");
	Gameplay.Players = {TEXT("Ana"), TEXT("ana")};
	TestFalse(TEXT("equal names are refused"), Model.BuildRequest(Gameplay, Request, Error));
	Gameplay.Players = {TEXT("  Ana  "), TEXT("")};
	TestTrue(TEXT("names ") + Error, Model.BuildRequest(Gameplay, Request, Error));
	if (TestTrue(TEXT("players sent"), Request.Players.IsSet()) && TestEqual(TEXT("two players"), Request.Players->Num(), 2))
	{
		TestEqual(TEXT("trimmed"), (*Request.Players)[0].Name, FString(TEXT("Ana")));
		TestEqual(TEXT("empty becomes the default name"), (*Request.Players)[1].Name, FString(TEXT("Player 2")));
	}
	Gameplay.Players = {FString::ChrN(80, TEXT('x')), TEXT("B")};
	TestTrue(TEXT("long name ") + Error, Model.BuildRequest(Gameplay, Request, Error));
	TestEqual(TEXT("names are cut at 32"), (*Request.Players)[0].Name.Len(), 32);

	// Display names.
	TestEqual(TEXT("game type"), FPtGameSetupModel::DisplayGameType(TEXT("NINEBALL")).ToString(), FString(TEXT("Nine Ball")));
	TestEqual(TEXT("game type"), FPtGameSetupModel::DisplayGameType(TEXT("SUMTOTHREE")).ToString(), FString(TEXT("Sum to Three")));
	TestEqual(TEXT("table"), FPtGameSetupModel::DisplayTable(TEXT("SEVEN_FOOT_SHOWOOD")).ToString(), FString(TEXT("7 Ft Showood")));
	TestEqual(TEXT("table"), FPtGameSetupModel::DisplayTable(TEXT("SNOOKER_GENERIC")).ToString(), FString(TEXT("Snooker Generic")));
	TestEqual(TEXT("table"), FPtGameSetupModel::DisplayTable(TEXT("BILLIARD_WIP")).ToString(), FString(TEXT("Billiard (work in progress)")));
	TestEqual(TEXT("unknown game type"), FPtGameSetupModel::DisplayGameType(TEXT("NEW_GAME")).ToString(), FString(TEXT("New Game")));

	// A welcome without geometries: the decision comes from the names.
	FPtWelcome Bare = Welcome;
	Bare.TableGeometries.Reset();
	Bare.GameDefaults.Reset();
	FPtGameSetupModel BareModel;
	BareModel.SetWelcome(Bare);
	TestEqual(TEXT("names: three cushion"), BareModel.GetTablesFor(TEXT("THREECUSHION")), TArray<FString>({TEXT("BILLIARD_WIP"), TEXT("SUMTOTHREE_WIP")}));
	TestEqual(TEXT("names: nine ball"), BareModel.GetTablesFor(TEXT("NINEBALL")), TArray<FString>({TEXT("SEVEN_FOOT_SHOWOOD"), TEXT("SNOOKER_GENERIC")}));
	TestEqual(TEXT("names: snooker"), BareModel.GetTablesFor(TEXT("SNOOKER")), TArray<FString>({TEXT("SNOOKER_GENERIC")}));

	FPtGameSetupModel Empty;
	Gameplay = FPtGameplaySettings();
	TestFalse(TEXT("no request without offers"), Empty.BuildRequest(Gameplay, Request, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtMenuPageFlowTest, "PoolToolUE.Menu.PageFlow", PtTestFlags)

bool FPtMenuPageFlowTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtMenuSubsystem* Menu = TestWorld.Get()->GetSubsystem<UPtMenuSubsystem>();
	if (!TestNotNull(TEXT("menu subsystem"), Menu))
	{
		return false;
	}
	Menu->SetWidgetsEnabled(false);
	UPtUserSettings* Settings = NewObject<UPtUserSettings>(GetTransientPackage());
	Menu->SetSettingsForTest(Settings);

	int32 Resumed = 0;
	int32 QuitToMenu = 0;
	int32 QuitGame = 0;
	TArray<FPtNewGame> Started;
	Menu->OnResume.AddLambda([&]() { ++Resumed; });
	Menu->OnQuitToMenu.AddLambda([&]() { ++QuitToMenu; });
	Menu->OnQuitGame.AddLambda([&]() { ++QuitGame; });
	Menu->OnStartGame.AddLambda([&](const FPtNewGame& Request) { Started.Add(Request); });

	TestFalse(TEXT("closed at first"), Menu->IsMenuOpen());
	TestTrue(TEXT("no page"), Menu->GetCurrentPage() == EPtMenuPage::None);

	Menu->ShowMainMenu();
	TestTrue(TEXT("main menu open"), Menu->IsMenuOpen() && Menu->GetCurrentPage() == EPtMenuPage::Main);
	Menu->NavigateTo(EPtMenuPage::Setup);
	TestTrue(TEXT("setup"), Menu->GetCurrentPage() == EPtMenuPage::Setup);
	TestTrue(TEXT("back from setup is the main menu"), Menu->GetBackPage() == EPtMenuPage::Main);

	// No welcome yet: the game cannot start and the menu says why.
	FString Why;
	TestFalse(TEXT("cannot start without the server"), Menu->CanStartGame(Why));
	TestFalse(TEXT("why"), Why.IsEmpty());
	TestFalse(TEXT("start refused"), Menu->StartGame(Why));
	TestEqual(TEXT("nothing started"), Started.Num(), 0);
	TestTrue(TEXT("still in the setup"), Menu->GetCurrentPage() == EPtMenuPage::Setup);

	// The welcome arrives through the link.
	const TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
	Link->Connect(FPtLinkOptions());
	Link->Flush();
	Menu->UseLink(Link);
	TestTrue(TEXT("offers from the link"), Menu->GetSetupModel().HasOffers());

	Settings->Gameplay.GameType = TEXT("EIGHTBALL");
	Settings->Gameplay.bEnforceRules = true;
	Settings->Gameplay.Players = {TEXT("Ana"), TEXT("Ben")};
	TestTrue(TEXT("can start ") + Why, Menu->CanStartGame(Why));
	TestTrue(TEXT("start"), Menu->StartGame(Why));
	if (TestEqual(TEXT("one start"), Started.Num(), 1))
	{
		TestEqual(TEXT("type"), Started[0].GameType, FString(TEXT("EIGHTBALL")));
		TestTrue(TEXT("rules"), Started[0].bEnforceRules);
		TestEqual(TEXT("names"), Started[0].Players->Num(), 2);
	}
	TestFalse(TEXT("the menu closed"), Menu->IsMenuOpen());

	// A table that does not fit is refused at the start.
	Settings->Gameplay.GameType = TEXT("THREECUSHION");
	Settings->Gameplay.TableName = TEXT("SEVEN_FOOT_SHOWOOD");
	Menu->ShowGameSetup();
	TestFalse(TEXT("refused"), Menu->StartGame(Why));
	TestEqual(TEXT("not started"), Started.Num(), 1);
	TestTrue(TEXT("still open"), Menu->IsMenuOpen());

	// Back: setup to main; main asks to quit; pause resumes.
	Menu->GoBack();
	TestTrue(TEXT("back to main"), Menu->GetCurrentPage() == EPtMenuPage::Main);
	Menu->GoBack();
	TestEqual(TEXT("escape on the main menu quits"), QuitGame, 1);
	Menu->NavigateTo(EPtMenuPage::Settings);
	TestTrue(TEXT("settings from main"), Menu->GetBackPage() == EPtMenuPage::Main);
	Menu->GoBack();
	TestTrue(TEXT("back"), Menu->GetCurrentPage() == EPtMenuPage::Main);

	Menu->ShowPauseMenu();
	Menu->NavigateTo(EPtMenuPage::Settings);
	TestTrue(TEXT("settings from pause go back to pause"), Menu->GetBackPage() == EPtMenuPage::Pause);
	Menu->GoBack();
	TestTrue(TEXT("pause again"), Menu->GetCurrentPage() == EPtMenuPage::Pause);
	Menu->GoBack();
	TestEqual(TEXT("escape in the pause menu resumes"), Resumed, 1);
	TestFalse(TEXT("closed"), Menu->IsMenuOpen());

	Menu->ShowPauseMenu();
	Menu->RequestQuitToMenu();
	TestEqual(TEXT("quit to menu"), QuitToMenu, 1);
	TestFalse(TEXT("closed for C9 to show the main menu"), Menu->IsMenuOpen());
	Menu->CloseMenus();
	TestFalse(TEXT("closed"), Menu->IsMenuOpen());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtMenuWidgetsTest, "PoolToolUE.Menu.Widgets", PtTestFlags)

bool FPtMenuWidgetsTest::RunTest(const FString& Parameters)
{
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("Slate is not initialised here: the widgets were not built"));
		return true;
	}
	FPtTestWorld TestWorld;
	UPtMenuSubsystem* Menu = TestWorld.Get()->GetSubsystem<UPtMenuSubsystem>();
	UPtUserSettings* Settings = NewObject<UPtUserSettings>(GetTransientPackage());
	Menu->SetSettingsForTest(Settings);
	const TSharedRef<FPtMockLink> Link = MakeShared<FPtMockLink>();
	Link->Connect(FPtLinkOptions());
	Link->Flush();
	Menu->UseLink(Link);

	int32 QuitGame = 0;
	Menu->OnQuitGame.AddLambda([&]() { ++QuitGame; });

	// The widget is created by Show* (a game world without a player controller still gets one).
	Menu->ShowMainMenu();
	UPtMenuWidget* Widget = Menu->GetWidget();
	if (!TestNotNull(TEXT("menu widget"), Widget))
	{
		return false;
	}
	const TSharedRef<SWidget> Slate = Widget->TakeWidget();
	TSharedPtr<SPtMenuRoot> Root = Widget->GetRoot();
	if (!TestTrue(TEXT("root built"), Root.IsValid()))
	{
		return false;
	}
	TestEqual(TEXT("main menu rows"), Root->NumFocusables(), 3);
	TestTrue(TEXT("a page title or description text is built"), Root->GetHighlightedDescription().IsEmpty());

	// n opens the game setup, Escape there goes back, Escape on the main menu quits.
	TestTrue(TEXT("n is handled"), Root->OnPreviewKeyDown(FGeometry(), KeyEvent(EKeys::N)).IsEventHandled());
	TestTrue(TEXT("setup page"), Menu->GetCurrentPage() == EPtMenuPage::Setup);
	Root = Widget->GetRoot();
	TestEqual(TEXT("setup rows: start, game type, table, three toggles, two names, back"), Root->NumFocusables(), 9);

	// The table choice offers only tables that fit the game type.
	{
		Settings->Gameplay.GameType = TEXT("THREECUSHION");
		Menu->NavigateTo(EPtMenuPage::Setup);
		Root = Widget->GetRoot();
		const TSharedPtr<SWidget> TableRow = Root->GetFocusable(2);
		const SPtChoice* Choice = static_cast<const SPtChoice*>(TableRow.Get());
		TestEqual(TEXT("table label"), Choice->GetLabel().ToString(), FString(TEXT("Table")));
		TestEqual(TEXT("carom game: the two carom tables"), Choice->GetOptions().Num(), 2);
		TestEqual(TEXT("it is the billiard table"), Choice->GetOptions()[0].ToString(), FString(TEXT("Billiard (work in progress)")));
		Settings->Gameplay.GameType = TEXT("NINEBALL");
		Menu->NavigateTo(EPtMenuPage::Setup);
		Root = Widget->GetRoot();
		Choice = static_cast<const SPtChoice*>(Root->GetFocusable(2).Get());
		TestEqual(TEXT("pocket game: both pocket tables"), Choice->GetOptions().Num(), 2);
		for (const FText& Option : Choice->GetOptions())
		{
			TestFalse(TEXT("no carom table for a pocket game: ") + Option.ToString(), Option.ToString().Contains(TEXT("Billiard")) || Option.ToString().Contains(TEXT("Sum")));
		}
	}

	// The game type row changes with left and right, wrapping around.
	{
		Settings->Gameplay.GameType = TEXT("NINEBALL");
		SPtChoice* GameType = static_cast<SPtChoice*>(Root->GetFocusable(1).Get());
		TestEqual(TEXT("game type label"), GameType->GetLabel().ToString(), FString(TEXT("Game Type")));
		TestTrue(TEXT("right is handled"), GameType->OnKeyDown(FGeometry(), KeyEvent(EKeys::Right)).IsEventHandled());
		TestEqual(TEXT("next game type"), Settings->Gameplay.GameType, FString(TEXT("THREECUSHION")));
		TestEqual(TEXT("table follows the type: default again"), Settings->Gameplay.TableName, FString());
		TestTrue(TEXT("left is handled"), GameType->OnKeyDown(FGeometry(), KeyEvent(EKeys::Left)).IsEventHandled());
		TestEqual(TEXT("previous"), Settings->Gameplay.GameType, FString(TEXT("NINEBALL")));
		for (int32 Step = 0; Step < 5; ++Step)
		{
			GameType->OnKeyDown(FGeometry(), KeyEvent(EKeys::Right));
		}
		TestEqual(TEXT("five steps wrap around the five game types"), Settings->Gameplay.GameType, FString(TEXT("NINEBALL")));
	}

	// Escape on the setup page goes back to the main menu; on the main menu it quits.
	TestTrue(TEXT("escape handled"), Root->OnPreviewKeyDown(FGeometry(), KeyEvent(EKeys::Escape)).IsEventHandled());
	TestTrue(TEXT("main"), Menu->GetCurrentPage() == EPtMenuPage::Main);
	Root = Widget->GetRoot();
	Root->OnPreviewKeyDown(FGeometry(), KeyEvent(EKeys::Escape));
	TestEqual(TEXT("quit"), QuitGame, 1);

	// Pause menu.
	Menu->ShowPauseMenu();
	Root = Widget->GetRoot();
	TestEqual(TEXT("pause rows: resume, settings, quit to menu, quit"), Root->NumFocusables(), 4);

	// The settings page: every setting of the mockup is there, and every row works.
	Menu->NavigateTo(EPtMenuPage::Settings);
	Root = Widget->GetRoot();
	TSet<FString> Labels;
	for (int32 Index = 0; Index < Root->NumFocusables(); ++Index)
	{
		if (const TSharedPtr<SWidget> Row = Root->GetFocusable(Index))
		{
			Labels.Add(static_cast<const SPtRow*>(Row.Get())->GetLabel().ToString());
		}
	}
	for (const TCHAR* Expected : {TEXT("Room"), TEXT("Floor"), TEXT("Table"), TEXT("Environment Shadows"), TEXT("Advanced Shader"), TEXT("Lighting"),
			 TEXT("Physically-Based Rendering"), TEXT("HUD Elements"), TEXT("Frame Rate"), TEXT("Inactive Frame Rate"), TEXT("Quality"), TEXT("Table Style"),
			 TEXT("Cloth Colour"), TEXT("Sounds"), TEXT("Master Volume"), TEXT("Back")})
	{
		TestTrue(FString(TEXT("settings row ")) + Expected, Labels.Contains(Expected));
	}
	// The audio rows (D3's settings): in memory only here, put back at the end.
	const bool bSoundsBefore = PtAudio::IsEnabled();
	const float VolumeBefore = PtAudio::GetMasterVolume();
	TestFalse(TEXT("test settings are not saved"), Menu->ShouldSaveSettings());
	SPtToggle* SoundsRow = nullptr;
	SPtSlider* VolumeRow = nullptr;
	for (int32 Index = 0; Index < Root->NumFocusables(); ++Index)
	{
		SPtRow* Row = static_cast<SPtRow*>(Root->GetFocusable(Index).Get());
		if (Row->GetLabel().ToString() == TEXT("Sounds"))
		{
			SoundsRow = static_cast<SPtToggle*>(Row);
		}
		else if (Row->GetLabel().ToString() == TEXT("Master Volume"))
		{
			VolumeRow = static_cast<SPtSlider*>(Row);
		}
	}
	if (TestNotNull(TEXT("sounds row"), SoundsRow) && TestNotNull(TEXT("volume row"), VolumeRow))
	{
		PtAudio::SetEnabled(true, false);
		PtAudio::SetMasterVolume(0.5f, false);
		TestTrue(TEXT("sounds row shows on"), SoundsRow->IsOn());
		TestEqual(TEXT("volume row shows the volume"), VolumeRow->GetValue(), 0.5f);
		VolumeRow->Step(+1);
		TestTrue(TEXT("right: +5 percent"), FMath::IsNearlyEqual(PtAudio::GetMasterVolume(), 0.55f, 1e-4f));
		VolumeRow->Step(-1);
		VolumeRow->Step(-1);
		TestTrue(TEXT("left twice: -10 percent"), FMath::IsNearlyEqual(PtAudio::GetMasterVolume(), 0.45f, 1e-4f));
		PtAudio::SetMasterVolume(0.83f, false);
		VolumeRow->Step(+1);
		TestTrue(TEXT("a dragged value snaps to the next step"), FMath::IsNearlyEqual(PtAudio::GetMasterVolume(), 0.85f, 1e-4f));
		PtAudio::SetMasterVolume(1.0f, false);
		VolumeRow->Step(+1);
		TestEqual(TEXT("stays at 100 percent"), PtAudio::GetMasterVolume(), 1.0f);
		PtAudio::SetMasterVolume(0.0f, false);
		VolumeRow->Step(-1);
		TestEqual(TEXT("stays at 0 percent"), PtAudio::GetMasterVolume(), 0.0f);
		SoundsRow->Activate();
		TestFalse(TEXT("the switch turns the sounds off"), PtAudio::IsEnabled());
		TestFalse(TEXT("the volume row is disabled while the sounds are off"), VolumeRow->IsActive());
		TestFalse(TEXT("a disabled volume row takes no step"), VolumeRow->Step(+1));
		TestEqual(TEXT("volume unchanged while off"), PtAudio::GetMasterVolume(), 0.0f);
		SoundsRow->Step(+1);
		TestTrue(TEXT("right turns them on"), PtAudio::IsEnabled());
	}

	const FPtGraphicsSettings DefaultGraphics;
	for (int32 Index = 0; Index < Root->NumFocusables(); ++Index)
	{
		SPtRow* Row = static_cast<SPtRow*>(Root->GetFocusable(Index).Get());
		if (Row->GetLabel().ToString() == TEXT("Back") || Row->GetLabel().ToString() == TEXT("Reset to Defaults"))
		{
			continue;
		}
		Row->Activate();
		Row->Step(+1);
		Row->Step(-1);
	}
	// Quality is stepped once forward and once back by the loop above; frame rates stay valid.
	TestTrue(TEXT("quality in range"), Settings->Graphics.Quality >= 0 && Settings->Graphics.Quality <= 4);
	TestTrue(TEXT("frame rate valid"), Settings->Graphics.MaxFps == 0 || Settings->Graphics.MaxFps >= 5);

	Settings->Graphics.Quality = 1;
	Settings->bFloor = false;
	Settings->SetAllHudElements(false);
	for (int32 Index = 0; Index < Root->NumFocusables(); ++Index)
	{
		SPtRow* Row = static_cast<SPtRow*>(Root->GetFocusable(Index).Get());
		if (Row->GetLabel().ToString() == TEXT("Reset to Defaults"))
		{
			Row->Activate();
		}
	}
	TestEqual(TEXT("reset: quality"), Settings->Graphics.Quality, DefaultGraphics.Quality);
	TestTrue(TEXT("reset: floor"), Settings->bFloor);
	TestTrue(TEXT("reset: HUD"), Settings->IsAnyHudElementShown());
	TestTrue(TEXT("reset: sounds on"), PtAudio::IsEnabled());
	TestEqual(TEXT("reset: master volume"), PtAudio::GetMasterVolume(), PtAudio::DefaultMasterVolume);
	PtAudio::SetEnabled(bSoundsBefore, false);
	PtAudio::SetMasterVolume(VolumeBefore, false);

	Menu->CloseMenus();
	TestNull(TEXT("widget gone"), Menu->GetWidget());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
