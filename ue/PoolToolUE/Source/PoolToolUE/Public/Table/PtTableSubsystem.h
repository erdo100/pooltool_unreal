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
//
// SpawnTable also moves the level's floor (tag PtFloor) to Z = -100 * height and its lamp
// (tag PtLamp, the rect light) over the table's centre, just under the lamp mesh.
//
// Demo (WAVE_C.md section 7): -PtDemo=Table builds a table with the balls of the mock's
// canned state and a camera. Options: -PtDemoTable=<TableName> (default BILLIARD_WIP),
// -PtDemoStyle=<style id>, -PtDemoCloth=blue|green|grey, -PtDemoFrontLight (a light from the camera side,
// to see the base of the table, which the level's lamp leaves dark), -PtDemoView=corner|side|end|top|
// close|low|lamp. It logs "[Table] demo ready".

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTrajectory.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtTableSubsystem.generated.h"

namespace PtPocket
{
	struct FShadowScene;
}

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

	// -- Added by C3 ---------------------------------------------------------------------

	/** The current carom style id (the first preset, tournament, until set). */
	FName GetCaromStyle() const;

	/** A style's name for menus ("Black ash, fluted legs"); empty for an unknown id. */
	FString GetCaromStyleDisplayName(FName Style) const;

	/**
	 * The carom cloth: blue (tournament blue), green or grey; NAME_None returns to the
	 * style's own cloth. Rebuilds a carom table that is shown.
	 */
	void SetCaromCloth(FName Cloth);

	/** The chosen cloth (NAME_None: the style's). */
	FName GetCaromCloth() const { return CaromCloth; }

	/** The cloth the carom table shows now: the chosen one or the style's. */
	FName GetEffectiveCaromCloth() const;

	/** The cloths SetCaromCloth takes. */
	TArray<FName> GetCaromCloths() const;

	// -- Added by D4 ---------------------------------------------------------------------

	/** What lies under the balls of the current table (cloth, pockets, floor), or null without a table. */
	const PtPocket::FShadowScene* GetShadowScene() const { return ShadowScene.Get(); }

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	/** Rebuild the shown table in the current style and cloth. */
	void RebuildTable();
	/** Move the level's floor and lamp to the current table. */
	void PlaceRoom();
	APtBallActor* SpawnBall(const FString& BallId, const TOptional<FString>& BallSet, double Radius, int32 Group);

	UPROPERTY()
	TObjectPtr<APtTableActor> Table;

	UPROPERTY()
	TArray<TObjectPtr<APtBallActor>> Balls;

	TOptional<FPtTableGeometry> Geometry;
	TSharedPtr<PtPocket::FShadowScene> ShadowScene;

	FName CaromStyle;
	FName CaromCloth;
};
