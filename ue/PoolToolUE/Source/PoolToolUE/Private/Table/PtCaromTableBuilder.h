// Owner: C3 (tables and balls). The procedural carom table: everything in centimetres in
// the table actor's space, which is the world frame of WAVE_C.md (the actor stands at the
// origin): X along the table (pooltool y), Y across (pooltool x), the cloth at Z = 0, the
// floor at Z = -100 * height.
//
// Exact from the geometry: the playing surface (0..100 l by 0..100 w), the cushion
// profile of FPtTableGeometry::Carom swept around it with mitred corners, the rail top
// height, the table height, the diamonds' positions along the rails and the lamp height.
// Everything else comes from the style (FPtCaromStyle).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Table/PtCaromStyle.h"
#include "Table/PtTableMesh.h"

/** The built table and where its main features are, for placing things and for tests. */
struct FPtCaromBuild
{
	FPtTableMesh Mesh;
	/** Centre of every diamond's top, in order: long rails (both), then short rails. */
	TArray<FVector> Diamonds;
	/** Points where the base stands on the floor. */
	TArray<FVector> FloorContacts;
	/** The cushion profile used, in cm (distance outwards, height). */
	TArray<FVector2D> CushionProfile;
	double RailTopZ = 0.0;
	double ApronBottomZ = 0.0;
	double FloorZ = 0.0;
	/** Lowest point of the lamp (its light-emitting side). */
	double LampZ = 0.0;
	/** Diamonds' distance outside the cushion line. */
	double DiamondOffset = 0.0;
	/** Outer extent of the frame in plan (cm). */
	FBox2D Outer = FBox2D(ForceInit);
	/** Where the lamp's light should sit (the centre of its glowing side). */
	FVector LampCenter = FVector::ZeroVector;
};

namespace PtCaromTable
{
	/**
	 * The carom block of a geometry, or one derived from its cushion width and height as
	 * ptserver.geometry does when the server sent none.
	 */
	FPtCaromTable CaromOf(const FPtTableGeometry& Geometry);

	/** Build the table. */
	FPtCaromBuild Build(const FPtTableGeometry& Geometry, const FPtCaromStyle& Style);

	/** Only the style's lamp, over any table (sized from its playing surface and box). */
	FPtCaromBuild BuildLampOnly(const FPtTableGeometry& Geometry, const FPtCaromStyle& Style);
}
