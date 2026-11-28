// Owner: C3 (tables and balls). A small reader for binary glTF files, for the tests that
// compare pooltool's table models with the server's geometry (PtTableTests.cpp). It reads
// mesh positions only and applies the node transforms, as ptserver.geometry._gltf_bounds
// does; nothing at runtime uses it.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

/** The positions of one mesh node, in the file's frame (glTF: metres, y up), node transforms applied. */
struct FPtGltfNodeMesh
{
	FString Name;
	TArray<FVector> Positions;
};

namespace PtGltf
{
	/** Every mesh node of the default scene. */
	bool ReadMeshes(const FString& Path, TArray<FPtGltfNodeMesh>& Out, FString& OutError);

	/** glTF axes to pooltool's, as Panda3D's loader turns them: (x, y, z) -> (x, -z, y). */
	inline FVector ToPooltool(const FVector& Gltf)
	{
		return FVector(Gltf.X, -Gltf.Z, Gltf.Y);
	}
}

#endif
