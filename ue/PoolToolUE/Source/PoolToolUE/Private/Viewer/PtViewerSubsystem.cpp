// Owner: C13 (viewer mode). See PtViewerSubsystem.h.

#include "Viewer/PtViewerSubsystem.h"

#include "Camera/PtCameraSubsystem.h"
#include "Core/PtLaunch.h"
#include "Core/PtLog.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Input/PtInputSubsystem.h"
#include "Link/PtLinkSubsystem.h"
#include "Misc/CommandLine.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Settings/PtUserSettings.h"
#include "Table/PtTableSubsystem.h"
#include "Viewer/PtViewerWidget.h"

namespace PtViewerDetail
{
	constexpr double MinSpeed = 0.125;
	constexpr double MaxSpeed = 8.0;

	/** What the show means by "the table" of a shot: the model folder, else the table type. */
	FString TableName(const FPtTableGeometry& Geometry)
	{
		return Geometry.Model.IsSet() ? Geometry.Model.GetValue() : Geometry.TableType.ToLower();
	}

	/** Same table, so it need not be rebuilt: name and playing surface. */
	FString TableKeyOf(const FPtTableGeometry& Geometry)
	{
		return FString::Printf(TEXT("%s|%.6f|%.6f|%.6f"), *TableName(Geometry), Geometry.W, Geometry.L, Geometry.Height);
	}

	void RunOnViewer(UWorld* World, void (UPtViewerSubsystem::*Method)())
	{
		UPtViewerSubsystem* Viewer = World != nullptr ? World->GetSubsystem<UPtViewerSubsystem>() : nullptr;
		if (Viewer != nullptr && Viewer->IsOpen())
		{
			(Viewer->*Method)();
		}
	}
}

static FAutoConsoleCommandWithWorldAndArgs GPtViewerNext(TEXT("pt.viewer.next"), TEXT("Viewer mode: next shot"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>&, UWorld* World)
	{
		PtViewerDetail::RunOnViewer(World, &UPtViewerSubsystem::NextShot);
	}));

static FAutoConsoleCommandWithWorldAndArgs GPtViewerPrevious(TEXT("pt.viewer.previous"), TEXT("Viewer mode: previous shot"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>&, UWorld* World)
	{
		PtViewerDetail::RunOnViewer(World, &UPtViewerSubsystem::PreviousShot);
	}));

static FAutoConsoleCommandWithWorldAndArgs GPtViewerClose(TEXT("pt.viewer.close"), TEXT("Viewer mode: close the viewer (answers the show request)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>&, UWorld* World)
	{
		PtViewerDetail::RunOnViewer(World, &UPtViewerSubsystem::Close);
	}));

static FAutoConsoleCommandWithWorldAndArgs GPtViewerParallel(TEXT("pt.viewer.parallel"),
	TEXT("Viewer mode: pt.viewer.parallel [0|1], without an argument it toggles parallel mode"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		UPtViewerSubsystem* Viewer = World != nullptr ? World->GetSubsystem<UPtViewerSubsystem>() : nullptr;
		if (Viewer != nullptr && Viewer->IsOpen())
		{
			Viewer->SetParallel(Args.Num() > 0 ? FCString::Atoi(*Args[0]) != 0 : !Viewer->IsParallel());
		}
	}));

// -- Wiring ------------------------------------------------------------------------------

void UPtViewerSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld() || PtLaunch::GetMode() != EPtMode::Viewer)
	{
		return;
	}
	FString Demo;
	bDemo = FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) && Demo == TEXT("Viewer");
	if (UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(&InWorld))
	{
		BindToLink(LinkSubsystem->GetLinkRef());
	}
	else
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Viewer] viewer mode without a link subsystem: nothing will be shown"));
	}
	BindToInput();
}

void UPtViewerSubsystem::BindToLink(const TSharedRef<IPtLink>& Link)
{
	if (TSharedPtr<IPtLink> Old = BoundLink.Pin())
	{
		Old->OnShowRequest.Remove(ShowHandle);
	}
	BoundLink = Link;
	ShowHandle = Link->OnShowRequest.AddUObject(this, &UPtViewerSubsystem::HandleShowRequest);
}

void UPtViewerSubsystem::BindToInput()
{
	UPtInputSubsystem* Input = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtInputSubsystem>() : nullptr;
	if (Input == nullptr || bInputBound)
	{
		return;
	}
	Input->OnNextShot.AddUObject(this, &UPtViewerSubsystem::NextShot);
	Input->OnPreviousShot.AddUObject(this, &UPtViewerSubsystem::PreviousShot);
	Input->OnTogglePause.AddUObject(this, &UPtViewerSubsystem::TogglePause);
	Input->OnRewind.AddUObject(this, &UPtViewerSubsystem::RewindShot);
	Input->OnFaster.AddUObject(this, &UPtViewerSubsystem::Faster);
	Input->OnSlower.AddUObject(this, &UPtViewerSubsystem::Slower);
	Input->OnCancel.AddUObject(this, &UPtViewerSubsystem::Close);
	// Wave D: C8's added viewer events (Enter toggles parallel mode, the arrows scrub).
	Input->OnToggleParallel.AddUObject(this, &UPtViewerSubsystem::ToggleParallel);
	Input->OnScrub.AddUObject(this, &UPtViewerSubsystem::Scrub);
	bInputBound = true;
}

void UPtViewerSubsystem::ToggleParallel()
{
	if (bOpen)
	{
		SetParallel(!bParallel);
	}
}

void UPtViewerSubsystem::Scrub(double PlaybackSeconds)
{
	UPtPlaybackSubsystem* Playback = bOpen && GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtPlaybackSubsystem>() : nullptr;
	if (Playback != nullptr && Playback->HasShot())
	{
		Playback->Seek(FMath::Clamp(Playback->GetTime() + PlaybackSeconds, 0.0, Playback->GetEndTime()));
	}
}

void UPtViewerSubsystem::Deinitialize()
{
	if (TSharedPtr<IPtLink> Link = BoundLink.Pin())
	{
		Link->OnShowRequest.Remove(ShowHandle);
	}
	BoundLink.Reset();
	if (bInputBound && GetWorld() != nullptr)
	{
		if (UPtInputSubsystem* Input = GetWorld()->GetSubsystem<UPtInputSubsystem>())
		{
			Input->OnNextShot.RemoveAll(this);
			Input->OnPreviousShot.RemoveAll(this);
			Input->OnTogglePause.RemoveAll(this);
			Input->OnRewind.RemoveAll(this);
			Input->OnFaster.RemoveAll(this);
			Input->OnSlower.RemoveAll(this);
			Input->OnCancel.RemoveAll(this);
			Input->OnToggleParallel.RemoveAll(this);
			Input->OnScrub.RemoveAll(this);
		}
	}
	bInputBound = false;
	RemoveWidget();
	Super::Deinitialize();
}

void UPtViewerSubsystem::HandleShowRequest(int64 Id, const FPtShow& Show, const TArray<FPtShotData>& InShots)
{
	ShowShots(Id, Show, InShots);
}

// -- Showing -----------------------------------------------------------------------------

bool UPtViewerSubsystem::CheckShots(const TArray<FPtShotData>& InShots, FString& OutError) const
{
	if (InShots.Num() == 0)
	{
		OutError = TEXT("show without shots");
		return false;
	}
	for (int32 Index = 0; Index < InShots.Num(); ++Index)
	{
		const FPtShotData& Shot = InShots[Index];
		if (!Shot.IsValid())
		{
			OutError = FString::Printf(TEXT("shot %d has no trajectory"), Index);
			return false;
		}
		if (!Shot.Header.Table.IsSet() || !Shot.Header.Balls.IsSet())
		{
			OutError = FString::Printf(TEXT("shot %d has no table or balls"), Index);
			return false;
		}
	}
	return true;
}

void UPtViewerSubsystem::Answer(int64 Id)
{
	if (Id == 0)
	{
		return;
	}
	if (TSharedPtr<IPtLink> Link = BoundLink.Pin())
	{
		Link->AnswerShow(Id);
	}
	else if (UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this))
	{
		LinkSubsystem->GetLink().AnswerShow(Id);
	}
}

void UPtViewerSubsystem::ShowShots(int64 InRequestId, const FPtShow& Show, const TArray<FPtShotData>& InShots)
{
	FString Error;
	if (!CheckShots(InShots, Error))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Viewer] cannot show: %s"), *Error);
		if (InRequestId != 0)
		{
			if (TSharedPtr<IPtLink> Link = BoundLink.Pin())
			{
				Link->AnswerError(InRequestId, PtProtocol::ErrorCode::InvalidField, Error);
			}
			else if (UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this))
			{
				LinkSubsystem->GetLink().AnswerError(InRequestId, PtProtocol::ErrorCode::InvalidField, Error);
			}
		}
		return;
	}
	if (bOpen)
	{
		// A new show before the user closed the old one: the old request is done.
		Close();
	}

	RequestId = InRequestId;
	Shots = InShots;
	Title = Show.Title;
	ShowCamera = Show.Camera;
	Current = 0;
	bParallel = Show.bParallel;
	bOpen = true;
	TableKey.Reset();
	if (bDemo)
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("PtViewerParallel")))
		{
			bParallel = true;
		}
		int32 StartShot = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("-PtViewerShot="), StartShot))
		{
			Current = FMath::Clamp(StartShot - 1, 0, Shots.Num() - 1);
		}
	}

	UE_LOG(LogPoolTool, Log, TEXT("[Viewer] show '%s': %d shots, %s"), *Title, Shots.Num(), bParallel ? TEXT("parallel") : TEXT("one at a time"));
	if (UWorld* World = GetWorld())
	{
		if (UPtInputSubsystem* Input = World->GetSubsystem<UPtInputSubsystem>())
		{
			Input->SetInputMode(EPtInputMode::Viewer);
		}
	}
	BuildScene();
	ApplyShowCamera();
	EnsureWidget();
	ApplyDemoOptions();
}

void UPtViewerSubsystem::BuildScene()
{
	UWorld* World = GetWorld();
	UPtTableSubsystem* Tables = World != nullptr ? World->GetSubsystem<UPtTableSubsystem>() : nullptr;
	UPtPlaybackSubsystem* Playback = World != nullptr ? World->GetSubsystem<UPtPlaybackSubsystem>() : nullptr;
	if (Tables == nullptr || Playback == nullptr || !Shots.IsValidIndex(Current))
	{
		return;
	}
	++SceneBuilds;

	// The table of the current shot (the first one in parallel mode); kept when it is the same table.
	const FPtShotData& TableShot = bParallel ? Shots[0] : Shots[Current];
	const FPtTableGeometry& Geometry = TableShot.Header.Table.GetValue();
	const FString Key = PtViewerDetail::TableKeyOf(Geometry);
	if (Tables->GetTable() == nullptr || Key != TableKey)
	{
		// Wave D: the player's carom style and cloth (C7's settings), as in game mode.
		if (const UPtUserSettings* Settings = UPtUserSettings::Get())
		{
			Settings->ApplyCaromLook(*Tables);
		}
		Tables->SpawnTable(PtViewerDetail::TableName(Geometry), Geometry);
		TableKey = Key;
	}
	Tables->ClearBalls();
	Playback->Stop();

	if (bParallel)
	{
		TArray<FPtPlaybackItem> Items;
		for (int32 Index = 0; Index < Shots.Num(); ++Index)
		{
			const FPtShotData& Shot = Shots[Index];
			FPtPlaybackItem Item;
			Item.Trajectory = Shot.Trajectory;
			Item.BallActors = Tables->SpawnShotBalls(Shot.Header.Balls.GetValue(), *Shot.Trajectory, Index);
			Items.Add(MoveTemp(Item));
		}
		Playback->PlayMany(Items);
	}
	else
	{
		const FPtShotData& Shot = Shots[Current];
		Tables->SpawnShotBalls(Shot.Header.Balls.GetValue(), *Shot.Trajectory, 0);
		Playback->Play(Shot);
	}
	Playback->SetSpeed(Speed);
	Playback->SetPaused(false);
	RefreshWidget();
}

void UPtViewerSubsystem::ApplyShowCamera()
{
	UWorld* World = GetWorld();
	UPtCameraSubsystem* Cameras = World != nullptr ? World->GetSubsystem<UPtCameraSubsystem>() : nullptr;
	if (Cameras == nullptr || !Shots.IsValidIndex(Current))
	{
		return;
	}
	if (ShowCamera.IsSet())
	{
		Cameras->ApplyCamera(ShowCamera.GetValue());
	}
	else
	{
		Cameras->ApplyDefaultView(Shots[bParallel ? 0 : Current].Header.Table.GetValue());
	}
}

void UPtViewerSubsystem::ApplyDemoOptions()
{
	if (!bDemo || bDemoReported)
	{
		return;
	}
	bDemoReported = true;
	double At = 0.0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-PtViewerAt="), At))
	{
		if (UPtPlaybackSubsystem* Playback = GetWorld()->GetSubsystem<UPtPlaybackSubsystem>())
		{
			Playback->Seek(At);
			Playback->SetPaused(true);
		}
	}
	RefreshWidget();
	UE_LOG(LogPoolTool, Log, TEXT("[Viewer] demo ready"));
}

// -- Widget ------------------------------------------------------------------------------

void UPtViewerSubsystem::EnsureWidget()
{
	UWorld* World = GetWorld();
	if (Widget != nullptr || World == nullptr || !World->IsGameWorld() || !FSlateApplication::IsInitialized())
	{
		RefreshWidget();
		return;
	}
	APlayerController* Controller = World->GetFirstPlayerController();
	if (Controller == nullptr)
	{
		return;
	}
	Widget = CreateWidget<UPtViewerWidget>(Controller, UPtViewerWidget::StaticClass());
	if (Widget != nullptr)
	{
		Widget->SetViewer(this);
		Widget->AddToViewport(10);
	}
}

void UPtViewerSubsystem::RefreshWidget()
{
	if (Widget != nullptr)
	{
		Widget->Refresh();
	}
}

void UPtViewerSubsystem::RemoveWidget()
{
	if (Widget != nullptr)
	{
		Widget->RemoveFromParent();
		Widget = nullptr;
	}
}

// -- Closing and navigating ----------------------------------------------------------------

void UPtViewerSubsystem::Close()
{
	if (!bOpen)
	{
		return;
	}
	const int64 Id = RequestId;
	bOpen = false;
	RequestId = 0;
	Shots.Reset();
	Current = 0;
	if (UWorld* World = GetWorld())
	{
		if (UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>())
		{
			Playback->Stop();
		}
		if (UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>())
		{
			Tables->ClearTable();
		}
	}
	TableKey.Reset();
	RemoveWidget();
	UE_LOG(LogPoolTool, Log, TEXT("[Viewer] closed, answering request %lld"), Id);
	Answer(Id);
}

bool UPtViewerSubsystem::IsOpen() const
{
	return bOpen;
}

int32 UPtViewerSubsystem::GetCurrentShot() const
{
	return Current;
}

int32 UPtViewerSubsystem::GetNumShots() const
{
	return Shots.Num();
}

void UPtViewerSubsystem::NextShot()
{
	if (!bOpen || Shots.Num() == 0)
	{
		return;
	}
	Current = (Current + 1) % Shots.Num();
	if (bParallel)
	{
		RefreshWidget();
	}
	else
	{
		BuildScene();
	}
}

void UPtViewerSubsystem::PreviousShot()
{
	if (!bOpen || Shots.Num() == 0)
	{
		return;
	}
	Current = (Current + Shots.Num() - 1) % Shots.Num();
	if (bParallel)
	{
		RefreshWidget();
	}
	else
	{
		BuildScene();
	}
}

void UPtViewerSubsystem::SetParallel(bool bInParallel)
{
	if (bParallel == bInParallel)
	{
		return;
	}
	bParallel = bInParallel;
	if (bOpen)
	{
		BuildScene();
	}
}

bool UPtViewerSubsystem::IsParallel() const
{
	return bParallel;
}

// -- Playback keys -------------------------------------------------------------------------

void UPtViewerSubsystem::TogglePause()
{
	if (UPtPlaybackSubsystem* Playback = bOpen && GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtPlaybackSubsystem>() : nullptr)
	{
		Playback->SetPaused(!Playback->IsPaused());
	}
}

void UPtViewerSubsystem::RewindShot()
{
	if (UPtPlaybackSubsystem* Playback = bOpen && GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtPlaybackSubsystem>() : nullptr)
	{
		Playback->Rewind();
		Playback->SetPaused(false);
	}
}

void UPtViewerSubsystem::SetSpeedClamped(double NewSpeed)
{
	Speed = FMath::Clamp(NewSpeed, PtViewerDetail::MinSpeed, PtViewerDetail::MaxSpeed);
	if (UPtPlaybackSubsystem* Playback = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UPtPlaybackSubsystem>() : nullptr)
	{
		Playback->SetSpeed(Speed);
	}
}

void UPtViewerSubsystem::Faster()
{
	if (bOpen)
	{
		SetSpeedClamped(Speed * 2.0);
	}
}

void UPtViewerSubsystem::Slower()
{
	if (bOpen)
	{
		SetSpeedClamped(Speed * 0.5);
	}
}

// -- List text -----------------------------------------------------------------------------

FString UPtViewerSubsystem::MakeShotLabel(int32 Index, const FPtShotHeader& Header)
{
	int32 BallHits = 0;
	int32 Cushions = 0;
	int32 Pockets = 0;
	for (const FPtEvent& Event : Header.Events)
	{
		if (Event.Type == TEXT("ball_ball"))
		{
			++BallHits;
		}
		else if (Event.Type.Contains(TEXT("cushion")))
		{
			++Cushions;
		}
		else if (Event.Type == TEXT("ball_pocket"))
		{
			++Pockets;
		}
	}
	FString Label = FString::Printf(TEXT("%2d   %5.1f s   ball hits %d   cushions %d"), Index + 1, Header.Duration, BallHits, Cushions);
	if (Pockets > 0)
	{
		Label += FString::Printf(TEXT("   pockets %d"), Pockets);
	}
	return Label;
}

FString UPtViewerSubsystem::GetShotLabel(int32 Index) const
{
	return Shots.IsValidIndex(Index) ? MakeShotLabel(Index, Shots[Index].Header) : FString();
}
