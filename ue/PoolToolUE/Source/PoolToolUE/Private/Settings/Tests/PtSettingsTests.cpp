// Settings tests (owner: C7). The mapping onto Unreal's scalability, the limits, what the
// settings file keeps, the new_game request and the scene switches.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Menu/PtMenuSubsystem.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Settings/PtUserSettings.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtSettingsMappingTest, "PoolToolUE.Settings.Mapping", PtTestFlags)

bool FPtSettingsMappingTest::RunTest(const FString& Parameters)
{
	UPtUserSettings* Settings = NewObject<UPtUserSettings>(GetTransientPackage());

	// Frame rate limits: 0 is unlimited, below 5 becomes 5, there is an upper bound.
	TestEqual(TEXT("0 unlimited"), UPtUserSettings::ClampFrameRate(0), 0);
	TestEqual(TEXT("negative unlimited"), UPtUserSettings::ClampFrameRate(-7), 0);
	TestEqual(TEXT("1 becomes 5"), UPtUserSettings::ClampFrameRate(1), 5);
	TestEqual(TEXT("4 becomes 5"), UPtUserSettings::ClampFrameRate(4), 5);
	TestEqual(TEXT("5 stays"), UPtUserSettings::ClampFrameRate(5), 5);
	TestEqual(TEXT("120 stays"), UPtUserSettings::ClampFrameRate(120), 120);
	TestEqual(TEXT("upper bound"), UPtUserSettings::ClampFrameRate(100000), 1000);

	// Shadows and shading follow the overall level and the switches.
	Settings->Graphics.Quality = 3;
	Settings->Graphics.bShadows = true;
	TestEqual(TEXT("shadows at epic"), Settings->GetShadowQualityLevel(), 3);
	Settings->Graphics.bShadows = false;
	TestEqual(TEXT("shadows off"), Settings->GetShadowQualityLevel(), 0);
	Settings->Graphics.Quality = 4;
	Settings->Graphics.bShadows = true;
	TestEqual(TEXT("cinematic shadows are capped at the group's 3"), Settings->GetShadowQualityLevel(), 3);

	Settings->Graphics.Quality = 0;
	Settings->bAdvancedShader = true;
	Settings->bPhysicallyBased = false;
	TestEqual(TEXT("low shading"), Settings->GetShadingQualityLevel(), 0);
	Settings->bPhysicallyBased = true;
	TestEqual(TEXT("physically based picks at least the high material level"), Settings->GetShadingQualityLevel(), 2);
	Settings->bAdvancedShader = false;
	TestEqual(TEXT("no advanced shader: the simplest level"), Settings->GetShadingQualityLevel(), 0);

	// The frame rate that applies follows the window.
	Settings->Graphics.MaxFps = 90;
	Settings->Graphics.InactiveFps = 15;
	TestEqual(TEXT("active"), Settings->GetEffectiveFps(true), 90);
	TestEqual(TEXT("inactive"), Settings->GetEffectiveFps(false), 15);

	// Sanitize.
	Settings->Graphics.Quality = 99;
	Settings->Graphics.MaxFps = 2;
	Settings->Graphics.InactiveFps = -3;
	Settings->Gameplay.Players = {TEXT("  Ana "), FString::ChrN(50, TEXT('y'))};
	Settings->Sanitize();
	TestEqual(TEXT("quality capped"), Settings->Graphics.Quality, 4);
	TestEqual(TEXT("fps 2 becomes 5"), Settings->Graphics.MaxFps, 5);
	TestEqual(TEXT("negative inactive fps is unlimited"), Settings->Graphics.InactiveFps, 0);
	TestEqual(TEXT("names trimmed"), Settings->Gameplay.Players[0], FString(TEXT("Ana")));
	TestEqual(TEXT("names cut"), Settings->Gameplay.Players[1].Len(), 32);
	Settings->Gameplay.Players = {TEXT(""), TEXT(" ")};
	Settings->Sanitize();
	TestEqual(TEXT("all names empty: the default players"), Settings->Gameplay.Players.Num(), 0);

	// HUD switch.
	Settings->SetAllHudElements(false);
	TestFalse(TEXT("no HUD element"), Settings->IsAnyHudElementShown());
	Settings->Hud.bPower = true;
	TestTrue(TEXT("one HUD element"), Settings->IsAnyHudElementShown());
	Settings->SetAllHudElements(true);
	TestTrue(TEXT("all"), Settings->Hud.bEnglish && Settings->Hud.bJack && Settings->Hud.bPower && Settings->Hud.bPlayerStats && Settings->Hud.bHelp && Settings->Hud.bLog && Settings->Hud.bLogo);

	// Reset.
	Settings->Graphics.Quality = 0;
	Settings->bLighting = false;
	Settings->CaromCloth = TEXT("green");
	Settings->Graphics.CaromTableStyle = TEXT("Oak");
	Settings->ResetPoolToolDefaults();
	const FPtGraphicsSettings Defaults;
	TestEqual(TEXT("quality reset"), Settings->Graphics.Quality, Defaults.Quality);
	TestTrue(TEXT("lighting reset"), Settings->bLighting);
	TestTrue(TEXT("cloth reset: the style's own"), Settings->GetCaromClothName().IsNone());
	TestTrue(TEXT("style reset"), Settings->GetCaromStyleName().IsNone());
	Settings->Graphics.CaromTableStyle = TEXT("Oak");
	TestEqual(TEXT("style name"), Settings->GetCaromStyleName(), FName(TEXT("Oak")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtSettingsFileTest, "PoolToolUE.Settings.File", PtTestFlags)

bool FPtSettingsFileTest::RunTest(const FString& Parameters)
{
	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("PtSettingsTest.ini"));
	IFileManager::Get().Delete(*Path);

	UPtUserSettings* Saved = NewObject<UPtUserSettings>(GetTransientPackage());
	Saved->Gameplay.GameType = TEXT("SNOOKER");
	Saved->Gameplay.TableName = TEXT("SNOOKER_GENERIC");
	Saved->Gameplay.Players = {TEXT("Ana"), TEXT("Ben")};
	Saved->Gameplay.bEnforceRules = false;
	Saved->Gameplay.bThreeDimensional = true;
	Saved->Gameplay.bCueCollision = false;
	Saved->Graphics.Quality = 1;
	Saved->Graphics.bShadows = false;
	Saved->Graphics.MaxFps = 75;
	Saved->Graphics.InactiveFps = 12;
	Saved->Graphics.CaromTableStyle = TEXT("Oak");
	Saved->Graphics.bRoom = false;
	Saved->Hud.bLog = false;
	Saved->Hud.bLogo = false;
	Saved->bFloor = false;
	Saved->bTable = false;
	Saved->bAdvancedShader = false;
	Saved->bLighting = false;
	Saved->bPhysicallyBased = false;
	Saved->CaromCloth = TEXT("green");
	// Not into the class defaults: other tests make settings objects that must start at the defaults.
	Saved->SaveConfig(CPF_Config, *Path, GConfig, false);
	GConfig->Flush(false, Path);

	UPtUserSettings* Loaded = NewObject<UPtUserSettings>(GetTransientPackage());
	Loaded->LoadConfig(nullptr, *Path);
	TestEqual(TEXT("game type"), Loaded->Gameplay.GameType, FString(TEXT("SNOOKER")));
	TestEqual(TEXT("table"), Loaded->Gameplay.TableName, FString(TEXT("SNOOKER_GENERIC")));
	TestEqual(TEXT("players"), Loaded->Gameplay.Players, TArray<FString>({TEXT("Ana"), TEXT("Ben")}));
	TestFalse(TEXT("enforce rules"), Loaded->Gameplay.bEnforceRules);
	TestTrue(TEXT("3d"), Loaded->Gameplay.bThreeDimensional);
	TestFalse(TEXT("cue collision"), Loaded->Gameplay.bCueCollision);
	TestEqual(TEXT("quality"), Loaded->Graphics.Quality, 1);
	TestFalse(TEXT("shadows"), Loaded->Graphics.bShadows);
	TestEqual(TEXT("fps"), Loaded->Graphics.MaxFps, 75);
	TestEqual(TEXT("inactive fps"), Loaded->Graphics.InactiveFps, 12);
	TestEqual(TEXT("style"), Loaded->Graphics.CaromTableStyle, FString(TEXT("Oak")));
	TestFalse(TEXT("room"), Loaded->Graphics.bRoom);
	TestFalse(TEXT("hud log"), Loaded->Hud.bLog);
	TestFalse(TEXT("hud logo"), Loaded->Hud.bLogo);
	TestTrue(TEXT("hud power stays"), Loaded->Hud.bPower);
	TestFalse(TEXT("floor"), Loaded->bFloor);
	TestFalse(TEXT("table"), Loaded->bTable);
	TestFalse(TEXT("advanced shader"), Loaded->bAdvancedShader);
	TestFalse(TEXT("lighting"), Loaded->bLighting);
	TestFalse(TEXT("pbr"), Loaded->bPhysicallyBased);
	TestEqual(TEXT("cloth"), Loaded->GetCaromClothName(), FName(TEXT("green")));

	GConfig->UnloadFile(Path);
	IFileManager::Get().Delete(*Path);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtSettingsNewGameTest, "PoolToolUE.Settings.NewGame", PtTestFlags)

bool FPtSettingsNewGameTest::RunTest(const FString& Parameters)
{
	UPtUserSettings* Settings = NewObject<UPtUserSettings>(GetTransientPackage());
	Settings->Gameplay.GameType = TEXT("EIGHTBALL");
	FPtNewGame Request = Settings->MakeNewGame();
	TestEqual(TEXT("type"), Request.GameType, FString(TEXT("EIGHTBALL")));
	TestFalse(TEXT("no table"), Request.Table.IsSet());
	TestFalse(TEXT("no players"), Request.Players.IsSet());

	Settings->Gameplay.TableName = TEXT("SNOOKER_GENERIC");
	Settings->Gameplay.Players = {TEXT("Ana"), TEXT("")};
	Settings->Gameplay.bEnforceRules = false;
	Settings->Gameplay.bThreeDimensional = true;
	Settings->Gameplay.bCueCollision = false;
	Request = Settings->MakeNewGame();
	TestEqual(TEXT("table"), Request.Table.Get(FString()), FString(TEXT("SNOOKER_GENERIC")));
	if (TestTrue(TEXT("players"), Request.Players.IsSet()) && TestEqual(TEXT("two"), Request.Players->Num(), 2))
	{
		TestEqual(TEXT("first"), (*Request.Players)[0].Name, FString(TEXT("Ana")));
		TestEqual(TEXT("an empty name is Player 2"), (*Request.Players)[1].Name, FString(TEXT("Player 2")));
	}
	TestFalse(TEXT("rules"), Request.bEnforceRules);
	TestTrue(TEXT("3d"), Request.bThreeDimensional);
	TestFalse(TEXT("cue"), Request.bCueCollision);

	// The request is what the protocol writes: it round-trips through its JSON.
	Settings->Gameplay.Players = {TEXT("Ana"), TEXT("Ana")};
	Request = Settings->MakeNewGame();
	TestFalse(TEXT("equal names: the server's default players instead"), Request.Players.IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtSettingsClothTest, "PoolToolUE.Settings.CaromCloth", PtTestFlags)

bool FPtSettingsClothTest::RunTest(const FString& Parameters)
{
	// Wave D: style and cloth are C3's names, handed to the table subsystem (C9 does it
	// before SpawnTable). C3 rebuilds a shown table; here no table is shown.
	FPtTestWorld TestWorld;
	UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
	UPtUserSettings* Settings = NewObject<UPtUserSettings>(GetTransientPackage());
	if (!TestNotNull(TEXT("table subsystem"), Tables))
	{
		return false;
	}
	const TArray<FName> Styles = Tables->GetCaromStyles();
	const TArray<FName> Cloths = Tables->GetCaromCloths();
	if (!TestTrue(TEXT("two styles and two cloths at least"), Styles.Num() >= 2 && Cloths.Num() >= 2))
	{
		return false;
	}
	Settings->Graphics.CaromTableStyle = Styles[1].ToString();
	Settings->CaromCloth = Cloths[1].ToString();
	Settings->ApplyCaromLook(*Tables);
	TestEqual(TEXT("style applied"), Tables->GetCaromStyle(), Styles[1]);
	TestEqual(TEXT("cloth applied"), Tables->GetCaromCloth(), Cloths[1]);

	Settings->Graphics.CaromTableStyle.Reset();
	Settings->CaromCloth.Reset();
	Settings->ApplyCaromLook(*Tables);
	TestEqual(TEXT("empty style: the default (first) style"), Tables->GetCaromStyle(), Styles[0]);
	TestTrue(TEXT("empty cloth: the style's own"), Tables->GetCaromCloth().IsNone());

	Settings->Graphics.CaromTableStyle = TEXT("no such style");
	Settings->CaromCloth = TEXT("no such cloth");
	Settings->ApplyCaromLook(*Tables);
	TestEqual(TEXT("unknown style: the default"), Tables->GetCaromStyle(), Styles[0]);
	TestTrue(TEXT("unknown cloth: the style's own"), Tables->GetCaromCloth().IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtSettingsSceneTest, "PoolToolUE.Settings.Scene", PtTestFlags)

bool FPtSettingsSceneTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	AActor* Floor = World->SpawnActor<AActor>();
	AActor* Room = World->SpawnActor<AActor>();
	AActor* Other = World->SpawnActor<AActor>();
	if (!TestTrue(TEXT("actors"), Floor != nullptr && Room != nullptr && Other != nullptr))
	{
		return false;
	}
	Floor->Tags.Add(TEXT("PtFloor"));
	Room->Tags.Add(TEXT("PtRoom"));

	UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();
	FPtTableGeometry Geometry;
	Geometry.TableType = TEXT("BILLIARD");
	APtTableActor* Table = Tables->SpawnTable(TEXT("BILLIARD_WIP"), Geometry);

	UPtUserSettings* Settings = NewObject<UPtUserSettings>(GetTransientPackage());
	UPtMenuSubsystem::ApplySceneSettings(World, *Settings);
	TestFalse(TEXT("floor shown"), Floor->IsHidden());
	TestFalse(TEXT("room shown"), Room->IsHidden());
	if (Table != nullptr)
	{
		TestFalse(TEXT("table shown"), Table->IsHidden());
	}

	Settings->bFloor = false;
	Settings->Graphics.bRoom = false;
	Settings->bTable = false;
	UPtMenuSubsystem::ApplySceneSettings(World, *Settings);
	TestTrue(TEXT("floor hidden"), Floor->IsHidden());
	TestTrue(TEXT("room hidden"), Room->IsHidden());
	TestFalse(TEXT("other actors are left alone"), Other->IsHidden());
	if (Table != nullptr)
	{
		// Without a tagged playing surface the whole table goes; C3 may tag a surface component PtPlayingSurface.
		TInlineComponentArray<UPrimitiveComponent*> Components;
		Table->GetComponents(Components);
		const bool bHasSurface = Components.ContainsByPredicate([](const UPrimitiveComponent* Component) { return Component->ComponentHasTag(TEXT("PtPlayingSurface")); });
		TestTrue(TEXT("table hidden (or all but its surface)"), Table->IsHidden() || bHasSurface);
	}

	Settings->bFloor = true;
	Settings->Graphics.bRoom = true;
	Settings->bTable = true;
	UPtMenuSubsystem::ApplySceneSettings(World, *Settings);
	TestFalse(TEXT("floor back"), Floor->IsHidden());
	TestFalse(TEXT("room back"), Room->IsHidden());
	if (Table != nullptr)
	{
		TestFalse(TEXT("table back"), Table->IsHidden());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
