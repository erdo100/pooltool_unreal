// Owner: C11 (ball in hand). What the player sees while placing a ball, drawn flat on the
// cloth around the ball (procedural meshes and the engine's vertex colour material, no
// assets):
//
//   free     a closed ring, blue
//   blocked  a broken ring with an X through the ball, orange; a thin orange ring marks the
//            ball in the way
//   area     the head string (BEHIND_LINE) or the D with its baulk line (SEMICIRCLE),
//            white lines; nothing for ANYWHERE
//   origin   a thin dashed light ring where the ball lay before
//   pick     two thin white rings around the ball the pointer would pick up
//
// Free and blocked differ in shape as well as in colour (blue against orange, never red
// against green), and every coloured part lies on a dark edge so it reads on any cloth.
// UPtBallInHandSubsystem spawns one marker and drives it.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "PtBallInHandMarker.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
struct FPtBallInHandArea;

UCLASS(NotPlaceable)
class POOLTOOLUE_API APtBallInHandMarker : public AActor
{
	GENERATED_BODY()

public:
	APtBallInHandMarker();

	/** The outline of the area (world units); hidden for ANYWHERE or an invalid area. */
	void ShowArea(const FPtBallInHandArea& Area);

	/** The ring around the ball at BallLocation (centre; the marker lies on the cloth below it). */
	void ShowSpot(const FVector& BallLocation, double RadiusCm, bool bFree);

	/** The ring around the ball in the way; unset hides it. */
	void ShowBlocker(const TOptional<FVector>& BallLocation, double RadiusCm);

	/** Where the ball lay before; unset hides it. */
	void ShowOrigin(const TOptional<FVector>& BallLocation, double RadiusCm);

	/** The ball the pointer would pick up; unset hides it. */
	void ShowPick(const TOptional<FVector>& BallLocation, double RadiusCm);

	/** Hide everything (the spot, the area, the rest). */
	void HideAll();

	/** What is shown, for tests and logs. */
	bool IsSpotVisible() const;
	bool IsShowingFree() const;
	bool IsShowingBlocked() const;
	bool IsAreaVisible() const;
	bool IsBlockerVisible() const;
	bool IsOriginVisible() const;
	bool IsPickVisible() const;

	/** Colours (linear RGB) of the marker parts. */
	static const FLinearColor FreeColor;
	static const FLinearColor BlockedColor;
	static const FLinearColor AreaColor;
	static const FLinearColor OriginColor;
	static const FLinearColor PickColor;

protected:
	/** Builds the meshes and materials (once, when the marker is spawned). */
	virtual void PostInitializeComponents() override;

private:
	UProceduralMeshComponent* MakeMesh(const TCHAR* Name);
	void Place(UProceduralMeshComponent* Mesh, const TOptional<FVector>& BallLocation, double RadiusCm);

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> SpotMesh;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> BlockerMesh;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> OriginMesh;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> PickMesh;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> AreaMesh;

	bool bShowingFree = false;
};
