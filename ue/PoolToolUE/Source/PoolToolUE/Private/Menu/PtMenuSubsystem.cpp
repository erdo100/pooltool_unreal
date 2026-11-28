// Owner: C7 (menus and settings). See PtMenuSubsystem.h.

#include "Menu/PtMenuSubsystem.h"

#include "Containers/Ticker.h"
#include "Core/PtLog.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "Input/PtPlayerController.h"
#include "Link/PtLinkSubsystem.h"
#include "Menu/PtMenuWidget.h"
#include "Misc/CommandLine.h"
#include "Settings/PtUserSettings.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"

namespace
{
	const FName FloorTag(TEXT("PtFloor"));
	const FName RoomTag(TEXT("PtRoom"));
	/** A component of the table actor that stays visible when the "Table" setting is off (C3's bare playing surface). */
	const FName PlayingSurfaceTag(TEXT("PtPlayingSurface"));
}

void UPtMenuSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UPtMenuSubsystem::Deinitialize()
{
	if (DemoTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(DemoTicker);
		DemoTicker.Reset();
	}
	if (const TSharedPtr<IPtLink> Link = LinkUsed.Pin())
	{
		Link->OnStatusChanged.Remove(LinkStatusHandle);
	}
	LinkUsed.Reset();
	if (UWorld* World = GetWorld(); World != nullptr && ActorSpawnedHandle.IsValid())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
	}
	ActorSpawnedHandle.Reset();
	RemoveWidget();
	bOpen = false;
	Super::Deinitialize();
}

void UPtMenuSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld())
	{
		return;
	}
	ActorSpawnedHandle = InWorld.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &UPtMenuSubsystem::OnActorSpawned));
	if (const UPtUserSettings* Settings = GetSettings())
	{
		ApplySceneSettings(&InWorld, *Settings);
	}

	FString Demo;
	if (FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) && Demo == TEXT("Menu"))
	{
		FString Page = TEXT("main");
		FParse::Value(FCommandLine::Get(), TEXT("-PtDemoPage="), Page);
		RunDemo(InWorld, Page);
	}
}

// ------------------------------------------------------------------------------------
// The frozen API

void UPtMenuSubsystem::ShowMainMenu()
{
	Open(EPtMenuPage::Main, EPtMenuPage::None);
}

void UPtMenuSubsystem::ShowGameSetup()
{
	Open(EPtMenuPage::Setup, EPtMenuPage::None);
}

void UPtMenuSubsystem::ShowSettings()
{
	Open(EPtMenuPage::Settings, bOpen ? CurrentPage : EPtMenuPage::None);
}

void UPtMenuSubsystem::ShowPauseMenu()
{
	Open(EPtMenuPage::Pause, EPtMenuPage::None);
}

void UPtMenuSubsystem::CloseMenus()
{
	RemoveWidget();
	bOpen = false;
	CurrentPage = EPtMenuPage::None;
	PreviousPage = EPtMenuPage::None;
}

bool UPtMenuSubsystem::IsMenuOpen() const
{
	return bOpen;
}

// ------------------------------------------------------------------------------------
// Navigation

EPtMenuPage UPtMenuSubsystem::GetBackPage() const
{
	switch (CurrentPage)
	{
	case EPtMenuPage::Setup:
		return EPtMenuPage::Main;
	case EPtMenuPage::Settings:
		return PreviousPage == EPtMenuPage::Pause ? EPtMenuPage::Pause : EPtMenuPage::Main;
	default:
		return EPtMenuPage::None;
	}
}

void UPtMenuSubsystem::Open(EPtMenuPage Page, EPtMenuPage ComingFrom)
{
	if (!LinkUsed.IsValid())
	{
		if (UPtLinkSubsystem* Links = UPtLinkSubsystem::Get(this))
		{
			UseLink(Links->GetLinkRef());
		}
	}
	CurrentPage = Page;
	PreviousPage = ComingFrom;
	bOpen = true;
	if (bWidgetsEnabled)
	{
		CreateWidgetIfNeeded();
		if (Widget != nullptr)
		{
			Widget->ShowPage(Page);
		}
	}
}

void UPtMenuSubsystem::NavigateTo(EPtMenuPage Page)
{
	Open(Page, bOpen ? CurrentPage : EPtMenuPage::None);
}

void UPtMenuSubsystem::GoBack()
{
	switch (CurrentPage)
	{
	case EPtMenuPage::Main:
		RequestQuitGame();
		break;
	case EPtMenuPage::Pause:
		RequestResume();
		break;
	case EPtMenuPage::Setup:
	case EPtMenuPage::Settings:
		{
			const EPtMenuPage Back = GetBackPage();
			Open(Back, EPtMenuPage::None);
		}
		break;
	default:
		break;
	}
}

void UPtMenuSubsystem::RequestResume()
{
	CloseMenus();
	OnResume.Broadcast();
}

void UPtMenuSubsystem::RequestQuitToMenu()
{
	CloseMenus();
	if (OnQuitToMenu.IsBound())
	{
		OnQuitToMenu.Broadcast();
	}
	else
	{
		ShowMainMenu();
	}
}

void UPtMenuSubsystem::RequestQuitGame()
{
	if (OnQuitGame.IsBound())
	{
		OnQuitGame.Broadcast();
	}
	else
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Menu] quit requested, nobody listens: exiting"));
		FPlatformMisc::RequestExit(false);
	}
}

// ------------------------------------------------------------------------------------
// Game setup

void UPtMenuSubsystem::UseLink(TSharedPtr<IPtLink> Link)
{
	if (const TSharedPtr<IPtLink> Old = LinkUsed.Pin())
	{
		Old->OnStatusChanged.Remove(LinkStatusHandle);
	}
	LinkUsed = Link;
	LinkStatusHandle.Reset();
	if (!Link.IsValid())
	{
		SetupModel.Clear();
		return;
	}
	LinkStatusHandle = Link->OnStatusChanged.AddUObject(this, &UPtMenuSubsystem::OnLinkStatus);
	if (Link->GetWelcome().IsSet())
	{
		SetWelcome(*Link->GetWelcome());
	}
}

void UPtMenuSubsystem::SetWelcome(const FPtWelcome& Welcome)
{
	SetupModel.SetWelcome(Welcome);
	if (Widget != nullptr && CurrentPage == EPtMenuPage::Setup)
	{
		Widget->RequestRefresh();
	}
}

void UPtMenuSubsystem::OnLinkStatus(EPtLinkStatus Status)
{
	if (const TSharedPtr<IPtLink> Link = LinkUsed.Pin())
	{
		if (Link->GetWelcome().IsSet() && (Status == EPtLinkStatus::Connected))
		{
			SetWelcome(*Link->GetWelcome());
		}
	}
}

bool UPtMenuSubsystem::CanStartGame(FString& Why) const
{
	FPtNewGame Request;
	const UPtUserSettings* Settings = const_cast<UPtMenuSubsystem*>(this)->GetSettings();
	if (Settings == nullptr)
	{
		Why = TEXT("No settings.");
		return false;
	}
	return SetupModel.BuildRequest(Settings->Gameplay, Request, Why);
}

bool UPtMenuSubsystem::StartGame(FString& Why)
{
	UPtUserSettings* Settings = GetSettings();
	if (Settings == nullptr)
	{
		Why = TEXT("No settings.");
		return false;
	}
	Settings->Sanitize();
	FPtNewGame Request;
	if (!SetupModel.BuildRequest(Settings->Gameplay, Request, Why))
	{
		return false;
	}
	if (bSaveSettings)
	{
		Settings->SaveSettings();
	}
	CloseMenus();
	OnStartGame.Broadcast(Request);
	return true;
}

// ------------------------------------------------------------------------------------
// Settings

UPtUserSettings* UPtMenuSubsystem::GetSettings()
{
	if (SettingsOverride != nullptr)
	{
		return SettingsOverride;
	}
	if (UPtUserSettings* Settings = UPtUserSettings::Get())
	{
		return Settings;
	}
	if (FallbackSettings == nullptr)
	{
		FallbackSettings = NewObject<UPtUserSettings>(this);
	}
	return FallbackSettings;
}

void UPtMenuSubsystem::SettingsChanged(bool bGraphicsOrScene)
{
	UPtUserSettings* Settings = GetSettings();
	if (Settings == nullptr)
	{
		return;
	}
	Settings->Sanitize();
	if (bGraphicsOrScene)
	{
		if (bApplyToEngine)
		{
			Settings->ApplyGraphicsToEngine();
		}
		ApplySceneSettings(GetWorld(), *Settings);
	}
	if (bSaveSettings)
	{
		Settings->SaveSettings();
	}
}

void UPtMenuSubsystem::DisplayChanged()
{
	UPtUserSettings* Settings = GetSettings();
	if (Settings == nullptr)
	{
		return;
	}
	if (bApplyToEngine)
	{
		Settings->ApplyResolutionSettings(false);
		Settings->ApplyNonResolutionSettings();
	}
	if (bSaveSettings)
	{
		Settings->SaveSettings();
	}
}

void UPtMenuSubsystem::SetNotice(const FString& Text)
{
	if (Notice == Text)
	{
		return;
	}
	Notice = Text;
	if (GetCurrentPage() == EPtMenuPage::Main)
	{
		RefreshPage();
	}
}

void UPtMenuSubsystem::RefreshPage()
{
	if (Widget != nullptr)
	{
		Widget->RequestRefresh();
	}
}

void UPtMenuSubsystem::ApplySceneSettings(UWorld* World, const UPtUserSettings& Settings)
{
	if (World == nullptr)
	{
		return;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (Actor->ActorHasTag(FloorTag))
		{
			Actor->SetActorHiddenInGame(!Settings.bFloor);
		}
		if (Actor->ActorHasTag(RoomTag))
		{
			Actor->SetActorHiddenInGame(!Settings.Graphics.bRoom);
		}
	}
	if (const UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>())
	{
		if (APtTableActor* Table = Tables->GetTable())
		{
			TInlineComponentArray<UPrimitiveComponent*> Components;
			Table->GetComponents(Components);
			const bool bHasSurface = Components.ContainsByPredicate([](const UPrimitiveComponent* Component) { return Component->ComponentHasTag(PlayingSurfaceTag); });
			if (bHasSurface)
			{
				Table->SetActorHiddenInGame(false);
				for (UPrimitiveComponent* Component : Components)
				{
					Component->SetHiddenInGame(!Settings.bTable && !Component->ComponentHasTag(PlayingSurfaceTag));
				}
			}
			else
			{
				Table->SetActorHiddenInGame(!Settings.bTable);
			}
		}
	}
	if (UGameViewportClient* Viewport = World->GetGameViewport())
	{
		Viewport->EngineShowFlags.SetLighting(Settings.bLighting);
	}
}

void UPtMenuSubsystem::OnActorSpawned(AActor* Actor)
{
	// A table appears after the settings were applied: hide it now if "Table" is off.
	if (Actor != nullptr && Actor->IsA<APtTableActor>())
	{
		if (const UPtUserSettings* Settings = GetSettings())
		{
			ApplySceneSettings(GetWorld(), *Settings);
		}
	}
}

// ------------------------------------------------------------------------------------
// Widget, input

void UPtMenuSubsystem::CreateWidgetIfNeeded()
{
	if (Widget != nullptr)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return;
	}
	APlayerController* Controller = World->GetFirstPlayerController();
	if (Controller != nullptr)
	{
		Widget = CreateWidget<UPtMenuWidget>(Controller, UPtMenuWidget::StaticClass());
	}
	else if (UGameInstance* GameInstance = World->GetGameInstance())
	{
		Widget = CreateWidget<UPtMenuWidget>(GameInstance, UPtMenuWidget::StaticClass());
	}
	else
	{
		Widget = CreateWidget<UPtMenuWidget>(World, UPtMenuWidget::StaticClass());
	}
	if (Widget == nullptr)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Menu] could not create the menu widget"));
		return;
	}
	Widget->Init(this);
	if (World->GetGameViewport() != nullptr)
	{
		Widget->AddToViewport(100);
	}
	else
	{
		UE_LOG(LogPoolTool, Verbose, TEXT("[Menu] no game viewport: the menu widget is built but not shown"));
	}
	if (Controller != nullptr && !bInputTaken)
	{
		bCursorWasShown = Controller->bShowMouseCursor;
		Controller->SetShowMouseCursor(true);
		Controller->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
		bInputTaken = true;
		if (APtPlayerController* PtController = Cast<APtPlayerController>(Controller))
		{
			PtController->InvalidateCursor(); // its next tick applies the menu's mode itself
		}
	}
}

void UPtMenuSubsystem::RemoveWidget()
{
	if (Widget != nullptr)
	{
		Widget->RemoveFromParent();
		Widget = nullptr;
	}
	if (bInputTaken)
	{
		bInputTaken = false;
		if (const UWorld* World = GetWorld())
		{
			if (APtPlayerController* PtController = Cast<APtPlayerController>(World->GetFirstPlayerController()))
			{
				// C8's controller owns the cursor and the input mode: let it apply the game's
				// mode again instead of restoring what the cursor was when the menu opened,
				// which may be older than the controller's own state (E1.2).
				PtController->InvalidateCursor();
			}
			else if (APlayerController* Controller = World->GetFirstPlayerController())
			{
				Controller->SetShowMouseCursor(bCursorWasShown);
				if (bCursorWasShown)
				{
					Controller->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
				}
				else
				{
					Controller->SetInputMode(FInputModeGameOnly());
				}
			}
		}
	}
}

// ------------------------------------------------------------------------------------
// Demo (-PtDemo=Menu)

void UPtMenuSubsystem::RunDemo(UWorld& InWorld, const FString& Page)
{
	DemoPage = Page.ToLower();
	DemoWaited = 0.0;
	DemoTicks = 0;
	if (UPtLinkSubsystem* Links = UPtLinkSubsystem::Get(this))
	{
		UseLink(Links->GetLinkRef());
	}
	DemoTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UPtMenuSubsystem::TickDemo));
}

bool UPtMenuSubsystem::TickDemo(float DeltaTime)
{
	DemoWaited += DeltaTime;
	if (DemoTicks == 0)
	{
		// The setup page needs the welcome; wait for it (the mock link answers within a tick or two).
		if (DemoPage == TEXT("setup") && !SetupModel.HasOffers() && DemoWaited < 10.0)
		{
			return true;
		}
		if (DemoPage == TEXT("setup"))
		{
			if (UPtUserSettings* Settings = GetSettings())
			{
				Settings->Gameplay.GameType = TEXT("NINEBALL");
			}
		}
		if (DemoPage == TEXT("settings"))
		{
			ShowSettings();
		}
		else if (DemoPage == TEXT("setup"))
		{
			ShowGameSetup();
		}
		else if (DemoPage == TEXT("pause"))
		{
			ShowPauseMenu();
		}
		else
		{
			ShowMainMenu();
		}
		DemoTicks = 1;
		return true;
	}
	// Give the widget a few frames to build, take the focus and scroll.
	if (++DemoTicks < 8)
	{
		return true;
	}
	int32 FocusRow = INDEX_NONE;
	if (FParse::Value(FCommandLine::Get(), TEXT("-PtDemoFocus="), FocusRow) && Widget != nullptr)
	{
		Widget->FocusRow(FocusRow);
		if (DemoTicks < 14)
		{
			return true;
		}
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Menu] demo ready"));
	DemoTicker.Reset();
	return false;
}
