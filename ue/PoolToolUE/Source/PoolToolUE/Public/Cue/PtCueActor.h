// Owner: C4 (cue and cue collision). Only UPtCueSubsystem is frozen; the actor is C4's.
//
// The cue stick. Its actor location is the tip of the cue, its forward axis (+X) runs from the
// tip along the cue to the butt, so the model sits in the actor with the tip at the origin.
// The pose comes from PtCue::ComputePose (pooltool's chain of nodes) for a stroke, and the
// strike animation moves the stick along its axis (pooltool's stroke offset: positive when
// drawn back).
//
// The model is pooltool's cue (pooltool/models/cue/, imported by
// Scripts/import_cue_models.py into /Game/PoolTool/Cue). Without that asset (a fresh
// worktree, tests) the actor builds a tapered stick of the same dimensions from a procedural
// mesh and logs a warning once.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "Cue/PtCueGeometry.h"
#include "GameFramework/Actor.h"

#include "PtCueActor.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMeshComponent;

UCLASS()
class POOLTOOLUE_API APtCueActor : public AActor
{
	GENERATED_BODY()

public:
	APtCueActor();

	/**
	 * Pose the cue for Stroke at a ball (world centimetres) of this radius. Resets the
	 * stroke offset and ends a running strike animation without its contact.
	 */
	void ApplyStroke(const FPtStroke& InStroke, const FVector& InBallLocation, double InBallRadiusCm, const PtCue::FCueSpecs& InSpecs);

	/** True after ApplyStroke: the cue knows its ball and stroke. */
	bool HasStroke() const { return bHasStroke; }

	/** Strike animation (the offset moves along the axis; Contact runs once when the tip meets the ball). */
	void BeginStrike(const FPtStroke& InStroke, TFunction<void()> OnContact);

	/** Advance the strike animation by DeltaSeconds (called from Tick; public so tests drive it). */
	void StepStrike(double DeltaSeconds);

	bool IsStriking() const { return Phase != EPhase::Idle && Phase != EPhase::Holding; }

	/** Stroke offset in metres: distance the stick is drawn back along its axis (negative in the follow-through). */
	double GetStrokeOffset() const { return StrokeOffset; }

	/**
	 * Draw the posed stick back along its axis by Metres (0: at the ball), for the player's
	 * own stroke (C8's OnStrokeDraw). Ignored while a strike animation runs.
	 */
	void SetDrawBack(double Metres);

	/** The tip in world centimetres (the actor's location). */
	FVector GetTipLocation() const { return GetActorLocation(); }

	/** Every cue mesh the actor loads (Scripts/import_cue_models.py); for the asset path test. */
	static TArray<FString> GetModelPaths();

	/** Unit vector from the tip toward the butt, in the world. */
	FVector GetAxisDirection() const { return GetActorForwardVector(); }

	/** The butt end in world centimetres. */
	FVector GetButtLocation() const;

	/** Whether the imported model is shown (false: the procedural stand-in). */
	bool IsUsingImportedModel() const { return bUsingImportedModel; }

	/** The pose last applied (pooltool frame, metres), for tests and the aim display. */
	const PtCue::FCuePose& GetPose() const { return Pose; }

	// Durations of the strike animation, seconds.
	static constexpr double DrawBackSeconds = 0.45;
	static constexpr double PauseSeconds = 0.08;
	static constexpr double FollowThroughSeconds = 0.10;

	/** How far the stick is drawn back for a cue speed V0 (m/s), metres. */
	static double PullbackForSpeed(double V0);

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	enum class EPhase : uint8
	{
		Idle,
		DrawBack,
		Pause,
		Forward,
		FollowThrough,
		Holding,
	};

	void BuildModel();
	void BuildFallbackMesh(const PtCue::FCueSpecs& InSpecs);
	void UpdatePose();
	void FinishContact();

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> ModelMeshes;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> FallbackMesh;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> FallbackMaterials;

	FPtStroke Stroke;
	FVector BallLocation = FVector::ZeroVector;
	double BallRadiusCm = 2.8575;
	PtCue::FCueSpecs Specs;
	PtCue::FCuePose Pose;
	bool bHasStroke = false;
	bool bUsingImportedModel = false;
	bool bModelBuilt = false;
	bool bSnookerModel = false;

	EPhase Phase = EPhase::Idle;
	double PhaseTime = 0.0;
	double StrokeOffset = 0.0;
	double Pullback = 0.0;
	double ForwardSeconds = 0.1;
	double FollowThroughOffset = 0.0;
	TFunction<void()> ContactCallback;
};
