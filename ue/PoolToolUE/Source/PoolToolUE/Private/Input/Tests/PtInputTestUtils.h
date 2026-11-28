// Owner: C8 (input and stroke). Helpers for the input tests: an event recorder and a cue
// ball on the table.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtProtocol.h"
#include "Engine/World.h"
#include "Input/PtInputSubsystem.h"
#include "Table/PtTableSubsystem.h"

namespace PtInputTest
{
	/** pooltool's pool ball radius. */
	inline constexpr double PoolBallRadius = 0.028575;

	/** Put a ball with this id on the table (pooltool metres). */
	inline void PlaceBall(UWorld* World, const FString& Id, double X, double Y, double Radius = PoolBallRadius)
	{
		FPtBall Ball;
		Ball.Id = Id;
		Ball.Pos = PoolToolCore::PtVector{X, Y, Radius};
		Ball.Radius = Radius;
		Ball.bOnTable = true;
		World->GetSubsystem<UPtTableSubsystem>()->SyncBalls({Ball});
	}

	/** Records every event of UPtInputSubsystem by name, in order. Declare it before the test world. */
	struct FRecorder
	{
		TArray<FString> Events;
		TArray<FPtStroke> Shots;
		TArray<FVector> Pointers;
		TArray<double> Scrubs;
		TArray<double> Draws;
		TArray<bool> CueVisibility;
		TArray<TPair<EPtCameraSlotAction, int32>> Slots;
		int32 StrokeChanges = 0;

		void Bind(UPtInputSubsystem* Input)
		{
			Input->OnShootRequested.AddLambda([this](const FPtStroke& Stroke) {
				Events.Add(TEXT("Shoot"));
				Shots.Add(Stroke);
			});
			Input->OnStrokeChanged.AddLambda([this](const FPtStroke&) { ++StrokeChanges; });
			Input->OnPointerMoved.AddLambda([this](const FVector& Point) {
				Events.Add(TEXT("PointerMoved"));
				Pointers.Add(Point);
			});
			Input->OnScrub.AddLambda([this](double Seconds) { Scrubs.Add(Seconds); });
			Input->OnStrokeDraw.AddLambda([this](double Cm) { Draws.Add(Cm); });
			Input->OnCueVisibilityChanged.AddLambda([this](bool bVisible) { CueVisibility.Add(bVisible); });
			Input->OnCameraSlotChoice.AddLambda([this](EPtCameraSlotAction Action, int32 Slot) { Slots.Emplace(Action, Slot); });
			Simple(Input->OnConfirm, TEXT("Confirm"));
			Simple(Input->OnCancel, TEXT("Cancel"));
			Simple(Input->OnNextShot, TEXT("NextShot"));
			Simple(Input->OnPreviousShot, TEXT("PreviousShot"));
			Simple(Input->OnTogglePause, TEXT("TogglePause"));
			Simple(Input->OnRewind, TEXT("Rewind"));
			Simple(Input->OnFaster, TEXT("Faster"));
			Simple(Input->OnSlower, TEXT("Slower"));
			Simple(Input->OnToggleHelp, TEXT("ToggleHelp"));
			Simple(Input->OnRequestAim, TEXT("RequestAim"));
			Simple(Input->OnUndoShot, TEXT("UndoShot"));
			Simple(Input->OnRequestBallInHand, TEXT("RequestBallInHand"));
			Simple(Input->OnRequestCallShot, TEXT("RequestCallShot"));
			Simple(Input->OnRequestPickBall, TEXT("RequestPickBall"));
			Simple(Input->OnRequestLeave, TEXT("RequestLeave"));
			Simple(Input->OnToggleParallel, TEXT("ToggleParallel"));
		}

		void Reset()
		{
			Events.Reset();
			Shots.Reset();
			Pointers.Reset();
			Scrubs.Reset();
			Draws.Reset();
			CueVisibility.Reset();
			Slots.Reset();
			StrokeChanges = 0;
		}

		FString Joined() const
		{
			return FString::Join(Events, TEXT(","));
		}

	private:
		void Simple(FPtOnInputEvent& Event, const TCHAR* Name)
		{
			Event.AddLambda([this, Name]() { Events.Add(Name); });
		}
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
