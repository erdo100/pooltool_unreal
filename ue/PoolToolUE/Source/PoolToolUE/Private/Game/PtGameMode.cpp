// Owner: C9 (game flow). See PtGameMode.h.

#include "Game/PtGameMode.h"

#include "Core/PtLaunch.h"
#include "Core/PtLog.h"
#include "Engine/World.h"
#include "Game/PtGameFlowSubsystem.h"
#include "Input/PtPlayerController.h"
#include "Link/PtLinkSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Settings/PtUserSettings.h"

APtGameMode::APtGameMode()
{
	PlayerControllerClass = APtPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
}

void APtGameMode::StartPlay()
{
	Super::StartPlay();

	UWorld* World = GetWorld();
	if (World == nullptr || !World->IsGameWorld())
	{
		return;
	}
	UPtGameFlowSubsystem* Flow = World->GetSubsystem<UPtGameFlowSubsystem>();
	UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this);
	if (Flow == nullptr || LinkSubsystem == nullptr)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Game] no game flow or link subsystem in this world: the game flow stays off"));
		return;
	}

	const EPtMode Mode = PtLaunch::GetMode();
	FString Demo;
	const bool bDemo = FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo);
	if (Mode == EPtMode::Game && bDemo && Demo != TEXT("Game"))
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Game] -PtDemo=%s: the game flow stays off for that demo"), *Demo);
		return;
	}

	Flow->BeginFlow(LinkSubsystem->GetLinkRef(), Mode);
	if (Mode != EPtMode::Game)
	{
		return;
	}
	Flow->WatchWindowFocus();
	// Wave D: -PtAutoplay=<n> plays n strokes without a person (from the main menu, or in the
	// -PtDemo=Game game), -PtAutoplayDelay=<s> per decision, -PtAutoplayQuit ends the game after.
	int32 AutoplayShots = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-PtAutoplay="), AutoplayShots) && AutoplayShots > 0)
	{
		float Delay = 1.0f;
		FParse::Value(FCommandLine::Get(), TEXT("-PtAutoplayDelay="), Delay);
		Flow->StartAutoplay(AutoplayShots, Delay, FParse::Param(FCommandLine::Get(), TEXT("PtAutoplayQuit")));
	}
	if (bDemo)
	{
		const UPtUserSettings* Settings = UPtUserSettings::Get();
		FPtNewGame Request = Settings != nullptr ? Settings->MakeNewGame() : FPtNewGame();
		FString GameType;
		if (FParse::Value(FCommandLine::Get(), TEXT("-PtGameType="), GameType))
		{
			Request.GameType = GameType;
			Request.Table.Reset(); // the settings' table may not suit another game type
		}
		if (Request.GameType.IsEmpty())
		{
			Request.GameType = TEXT("THREECUSHION");
		}
		Flow->StartDemo(Request);
	}
}
