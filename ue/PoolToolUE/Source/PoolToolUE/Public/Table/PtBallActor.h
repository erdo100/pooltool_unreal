// Owner: C3 (tables and balls). B1 wrote this stub; the members marked frozen are used by
// other packages (C2 moves balls, C4/C8/C11/C12 find them). C3 adds the rest (mesh, ball
// set materials).
//
// The actor's location is the ball's centre and its rotation is the ball's rotation (C2
// sets both from the trajectory). The mesh is a child, scaled to the radius and turned by
// a fixed rotation per ball id, as pooltool turns each ball's sphere at random (so the
// numbers do not all face up). Models: the ball set's model of this id
// (Scripts/import_balls_models.py, UPtBallSetData), pooltool's fallback (pooltool_pocket
// "cue") for a ball without a set, and the engine's sphere in a plain colour when the
// assets are missing.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "PtBallActor.generated.h"

class UStaticMesh;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class USceneComponent;

UCLASS()
class POOLTOOLUE_API APtBallActor : public AActor
{
	GENERATED_BODY()

public:
	APtBallActor();

	/** Frozen: set up as pooltool's ball BallId of BallSet (unset: plain ball), radius in metres. */
	void SetBall(const FString& InBallId, const TOptional<FString>& InBallSet, double RadiusMetres);

	/** Frozen: pooltool's ball id. */
	const FString& GetBallId() const { return BallId; }

	/** Frozen: the group (viewer's parallel shots; 0 in game mode). */
	int32 Group = 0;

	/** Frozen: radius in centimetres. */
	double GetRadiusCm() const { return RadiusCm; }

	/** Frozen: show or hide (pocketed, off the table). */
	void SetOnTable(bool bOnTable);

	// -- C3 ------------------------------------------------------------------------------

	/** The ball set it was set up with (unset: none). */
	const TOptional<FString>& GetBallSet() const { return BallSet; }

	/** Whether it is shown (SetOnTable). */
	bool IsOnTable() const { return bOnTable; }

	UStaticMeshComponent* GetMesh() const { return Mesh; }

	/** Whether the ball shows its set's model (false: the engine's sphere in a plain colour). */
	bool HasModel() const { return bHasModel; }

	/** The model for a ball: the set's data asset, else the naming convention; null if missing. */
	static UStaticMesh* FindModel(const FString& Set, const FString& BallId);

	/** The plain colour of a ball id when its model is missing (sRGB-ish, for the stand-in). */
	static FLinearColor StandInColor(const FString& BallId);

	/** D4's contact shadow material (Scripts/import_pocket_materials.py); for the asset path test. */
	static FString GetContactShadowMaterialPath();

	// -- D4 ------------------------------------------------------------------------------

	/**
	 * The flat disc under the ball that shows its height (PtPocketShadow.h): it lies on the
	 * cloth, or on the floor for a ball outside the table, and fades as the ball rises.
	 */
	UStaticMeshComponent* GetContactShadow() const { return ContactShadow; }

	/** Whether the contact shadow is shown now (the ball is above the cloth or the floor). */
	bool IsContactShadowVisible() const { return bShadowVisible; }

	/** The shadow's opacity at its centre and its radius in centimetres, as last placed. */
	float GetContactShadowStrength() const { return ShadowStrength; }
	double GetContactShadowRadius() const { return ShadowRadius; }

	/** Place the contact shadow for the ball's current location (it follows every move by itself). */
	void UpdateContactShadow();

private:
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> ContactShadow;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> ShadowMaterial;

	void OnBallMoved(USceneComponent* Updated, EUpdateTransformFlags Flags, ETeleportType Teleport);
	void HideContactShadow();
	void SetUpContactShadow();

	bool bShadowSetUp = false;
	bool bOnTable = true;
	bool bHasModel = false;
	bool bShadowVisible = false;
	float ShadowStrength = 0.0f;
	double ShadowRadius = 0.0;

protected:
	FString BallId;
	TOptional<FString> BallSet;
	double RadiusCm = 2.8575;
};
