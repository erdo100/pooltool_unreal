// Owner: C3 (tables and balls). Materials for the procedural table and the stand-in balls:
// a dynamic instance of one of the parent materials of Scripts/import_table_materials.py,
// with the parameters of an FPtSurfaceLook. Without Content/ (tests, a fresh worktree) the
// engine's /Engine/BasicShapes/BasicShapeMaterial stands in (its "Color"), with one
// warning per process.

#pragma once

#include "CoreMinimal.h"
#include "Table/PtCaromStyle.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;

namespace PtTableMaterials
{
	/** /Game/PoolTool/Materials/M_PtCloth, M_PtWood, M_PtPaint or M_PtEmissive. */
	FString ParentPath(EPtSurfaceKind Kind);

	/** The parent for a kind, or the engine's basic shape material when it is missing. */
	UMaterialInterface* Parent(EPtSurfaceKind Kind, bool* bOutIsOwn = nullptr);

	/** A dynamic material showing Look, outered to Outer. */
	UMaterialInstanceDynamic* Make(UObject* Outer, const FPtSurfaceLook& Look);

	/** Load an asset by object path if its package exists (no "can't find file" warnings). */
	UObject* LoadIfExists(const FString& ObjectPath);

	/**
	 * Report a missing generated asset: a warning in the game and the editor, a plain log
	 * line while automation tests run (they run without Content/ on purpose, WAVE_C.md 6).
	 */
	void LogMissing(const FString& Message);
}
