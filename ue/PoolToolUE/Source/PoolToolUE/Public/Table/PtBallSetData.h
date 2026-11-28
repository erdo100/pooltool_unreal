// Owner: C3 (tables and balls). One pooltool ball set as imported by
// Scripts/import_balls_models.py: which static mesh draws which ball id. The script writes
// one asset per set, /Game/PoolTool/Balls/<set>/DA_<set>, with every <id>.glb of the set
// and the ids of its conversion.json (generic_snooker's red_01 .. red_15 draw "red").

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"

#include "PtBallSetData.generated.h"

class UStaticMesh;

UCLASS(BlueprintType)
class POOLTOOLUE_API UPtBallSetData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** pooltool's BallSet name (the folder under pooltool/models/balls). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PoolTool")
	FString SetName;

	/** Ball id to its model. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PoolTool")
	TMap<FString, TSoftObjectPtr<UStaticMesh>> Models;

	/** The asset of a set: /Game/PoolTool/Balls/<set>/DA_<set>. */
	static FString AssetPath(const FString& Set);

	/** The mesh of a ball by the convention of the import script, without the data asset. */
	static FString MeshPath(const FString& Set, const FString& ModelId);
};
