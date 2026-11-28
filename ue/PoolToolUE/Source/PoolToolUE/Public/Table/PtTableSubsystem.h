// Owner: C3 (tables and balls). B1 wrote this stub; the public API below is frozen for
// wave C (C2, C4, C5, C9, C11 to C14 call it). C3 may add members and fills in the bodies.
//
// World frame (all packages): pooltool's origin is the world origin, so a position from
// PtUnits::ToUnrealLocation is a world location. The cloth is at Z = 0, pooltool's x runs
// along Unreal's Y and y along X (CONTRACT.md 4.4); the floor is at Z = -100 * height.
// The level (Scripts/build_level.py) holds an empty actor "PtTableAnchor" at the origin
// and the floor tagged "PtFloor"; C3 moves the floor to the table's height.
//
// Tables: pool and snooker from pooltool's .glb models (imported by editor Python into
// /Game/PoolTool/Tables, Scripts/import_*.py), the carom tables built procedurally from
// FPtTableGeometry::Carom with switchable style presets. Balls: every ball set.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTrajectory.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtTableSubsystem.generated.h"

class APtBallActor;
class APtTableActor;

UCLASS()
class POOLTOOLUE_API UPtTableSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Build the table (replacing any): the model table, or the procedural carom table when Geometry has no model. */
	APtTableActor* SpawnTable(const FString& TableName, const FPtTableGeometry& Geometry);

	/** The current table, or null. */
	APtTableActor* GetTable() const;

	/** The current table's geometry (pooltool units), unset without a table. */
	const TOptional<FPtTableGeometry>& GetGeometry() const;

	/** Remove table and balls. */
	void ClearTable();

	/** Game mode: spawn or move every ball of a state (group 0): position, on_table, ball set. */
	void SyncBalls(const TArray<FPtBall>& Balls);

	/**
	 * Viewer and export: spawn the balls of a shot sent without game state at their
	 * positions at t = 0, in Group (one group per shot in the viewer's parallel mode).
	 * Returns the actors by ball id, ready for FPtPlaybackItem.
	 */
	TMap<FString, TWeakObjectPtr<AActor>> SpawnShotBalls(const TArray<FPtShotBall>& Balls, const FPtTrajectory& Trajectory, int32 Group = 0);

	/** The ball with this id in Group, or null. */
	APtBallActor* FindBall(const FString& BallId, int32 Group = 0) const;

	/** Every ball of Group. */
	TArray<APtBallActor*> GetBalls(int32 Group = 0) const;

	/** Remove every ball of every group. */
	void ClearBalls();

	/** Carom table style presets (C3); the first is the default. */
	TArray<FName> GetCaromStyles() const;

	/** Switch the carom table's style (rail and apron profile, legs, materials, cloth colour). */
	void SetCaromStyle(FName Style);

private:
	UPROPERTY()
	TObjectPtr<APtTableActor> Table;

	UPROPERTY()
	TArray<TObjectPtr<APtBallActor>> Balls;

	TOptional<FPtTableGeometry> Geometry;
};
