// Editor module (owner: the integrator). Functions the editor-Python scripts need that
// Unreal's Python API lacks; Python sees them as unreal.PtEditorLibrary.<snake_case>.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "PtEditorLibrary.generated.h"

UCLASS()
class POOLTOOLUEEDITOR_API UPtEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Shader compile jobs still queued or running. */
	UFUNCTION(BlueprintCallable, Category = "PoolTool")
	static int32 GetNumRemainingShaderJobs();

	/** Assets (static meshes, textures, materials) still compiling asynchronously. */
	UFUNCTION(BlueprintCallable, Category = "PoolTool")
	static int32 GetNumRemainingAssetCompilations();

	/** Block until every shader job and asset compilation is done. */
	UFUNCTION(BlueprintCallable, Category = "PoolTool")
	static void FinishAllCompilation();

	/** The repository root (two levels above the project), for scripts that read pooltool's files. */
	UFUNCTION(BlueprintCallable, Category = "PoolTool")
	static FString GetRepositoryRoot();
};
