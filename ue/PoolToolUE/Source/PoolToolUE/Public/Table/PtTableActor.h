// Owner: C3 (tables and balls). B1 wrote this stub; the members marked frozen are read by
// other packages (C4 cue collision, C11 ball in hand, C12 pockets). C3 adds the rest.
//
// The actor stands at the world origin with no rotation, so its space is the world frame
// of WAVE_C.md. A pool or snooker table shows pooltool's model as imported by
// Scripts/import_table_models.py (/Game/PoolTool/Tables/<model>/SM_<model>, already in this
// frame); a carom table (no model) is built procedurally (PtCaromTableBuilder) in a
// style. The lamp over the table is a separate mesh that casts no shadow.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "GameFramework/Actor.h"
#include "Table/PtCaromStyle.h"

#include "PtTableActor.generated.h"

class UProceduralMeshComponent;
class UStaticMeshComponent;
struct FPtCaromBuild;

UCLASS()
class POOLTOOLUE_API APtTableActor : public AActor
{
	GENERATED_BODY()

public:
	APtTableActor();

	/** Frozen: TableName member name (SEVEN_FOOT_SHOWOOD, ...). */
	FString TableName;

	/** Frozen: the geometry this table was built from (pooltool units). */
	FPtTableGeometry Geometry;

	/** Frozen: the playing surface in world centimetres (Z = 0 .. ball height is up to the caller). */
	FBox2D GetPlayingSurface() const;

	/** Frozen: pocket centres in world centimetres, by pocket id (empty for carom tables). */
	TMap<FString, FVector> GetPocketLocations() const;

	// -- C3 ------------------------------------------------------------------------------

	/**
	 * (Re)build the table from Geometry: the model, or the procedural carom table in Style
	 * with this cloth colour (linear). A model table gets the first (plain) style's lamp.
	 */
	void Build(const FPtCaromStyle& Style, const FLinearColor& ClothColor);

	/** Whether this is a procedural table (no model, or the model asset is missing). */
	bool IsProcedural() const { return bProcedural; }

	/** Whether the model asset was missing and a plain stand-in was built instead. */
	bool IsStandIn() const { return bStandIn; }

	/** The procedural build (parts, diamonds, floor contacts), or null for a model table. */
	const FPtCaromBuild* GetCaromBuild() const { return CaromBuild.Get(); }

	/** The style the table was built in. */
	FName GetStyleId() const { return StyleId; }

	/** Where the lamp's light belongs: the centre of its glowing side (world cm). */
	FVector GetLampCenter() const { return LampCenter; }

	/**
	 * Show or hide the lamp mesh (not its light). A camera above the lamp's height
	 * (lights_height) looks at the lamp, not the table; such views hide it.
	 */
	void SetLampVisible(bool bVisible);

	UProceduralMeshComponent* GetCaromMesh() const { return CaromMesh; }
	UProceduralMeshComponent* GetLampMesh() const { return LampMesh; }

	/**
	 * D4: the baskets under the pockets of a model whose pockets have no cup (the snooker
	 * model: a hole through the slate). Empty for the pool model, which has cups, and for
	 * carom tables.
	 */
	UProceduralMeshComponent* GetPocketMesh() const { return PocketMesh; }
	UStaticMeshComponent* GetModelMesh() const { return ModelMesh; }

	/** The model's static mesh path: /Game/PoolTool/Tables/<model>/SM_<model>.SM_<model>. */
	static FString ModelPath(const FString& Model);

private:
	void ShowMesh(UProceduralMeshComponent* Component, const FPtCaromBuild& Build, const FPtCaromStyle& Style, const FLinearColor& ClothColor, bool bLamp);

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> CaromMesh;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> LampMesh;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> ModelMesh;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> PocketMesh;

	TSharedPtr<FPtCaromBuild> CaromBuild;
	FName StyleId;
	FVector LampCenter = FVector::ZeroVector;
	bool bProcedural = false;
	bool bStandIn = false;
};
