// Owner: C14 (frame export). Stand-ins for what other packages do once they land, so an
// export shows a moving scene while they are stubs (wave C builds every package against
// the others' stubs). Each one switches itself on only when the package did not do its
// part, says so once in the log, and stays dormant once the package is there:
//
//   C3 (tables, balls): an actor without any primitive gets a plain mesh from the engine's
//      basic shapes (cloth, rails and pockets for the table; a coloured sphere per ball).
//   C2 (player): if Seek does not move the balls, they are put where the trajectory says
//      (CONTRACT.md 4.3 through FPtTrajectory, as C2 will) after every Seek.
//   C5 (cameras): if ApplyDefaultView leaves the camera at the origin, a view from behind
//      the head rail that frames the whole table.
//
// The integrator may delete this file once C2, C3 and C5 are merged; nothing else needs it.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTrajectory.h"

class AActor;
class UPtPlaybackSubsystem;
class UWorld;

class FPtExportStandIns
{
public:
	/** Give the table and the balls a simple mesh where C3 gave them none. */
	static void DressScene(AActor* Table, const FPtTableGeometry& Geometry, const TMap<FString, TWeakObjectPtr<AActor>>& Balls);

	/**
	 * Find out whether the player moves the balls: Seek to the middle of the shot and back,
	 * and see if the ball that moves most by then got there. Call after PlayMany, before
	 * the first frame.
	 */
	void CheckPlayer(UPtPlaybackSubsystem& Playback, const TSharedPtr<const FPtTrajectory>& Trajectory,
		const TMap<FString, TWeakObjectPtr<AActor>>& Balls);

	/** After Playback.Seek(Time): put the balls where the trajectory says, if the player does not. */
	void Apply(double Time) const;

	/** Whether Apply moves the balls (the player did not). */
	bool IsPlacingBalls() const { return bPlaceBalls; }

	/**
	 * A view from behind the head rail, pitched down, that frames the table's box at
	 * Width x Height; horizontal field of view from pooltool's 30 degrees vertical.
	 */
	static void FramingView(const FPtTableGeometry& Geometry, int32 Width, int32 Height, FTransform& OutView, float& OutFovDegrees);

	/** The stand-in colour of a ball id (cue white, carom and snooker colours, pool numbers). */
	static FLinearColor BallColour(const FString& BallId);

private:
	struct FBall
	{
		TWeakObjectPtr<AActor> Actor;
		int32 Index = INDEX_NONE;
		FQuat Start = FQuat::Identity;
	};

	TSharedPtr<const FPtTrajectory> Trajectory;
	TArray<FBall> Balls;
	bool bPlaceBalls = false;
};
