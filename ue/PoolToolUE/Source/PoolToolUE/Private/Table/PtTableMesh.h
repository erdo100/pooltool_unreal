// Owner: C3 (tables and balls). Mesh data for the procedural carom table and the shapes it
// is made of: a profile swept around the playing surface (cushions, rail, apron), boxes,
// lofted columns, ruled panels, cylinders and flat inlays. Plain arrays in centimetres, so
// the builder can be tested without a world; APtTableActor hands them to a
// UProceduralMeshComponent, one section per EPtTablePart.

#pragma once

#include "CoreMinimal.h"
#include "Table/PtCaromStyle.h"

/** One mesh section: triangles with per-vertex normals and UVs (UVs in metres). */
struct FPtMeshSection
{
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<int32> Triangles;

	bool IsEmpty() const { return Triangles.Num() == 0; }
	int32 NumTriangles() const { return Triangles.Num() / 3; }

	int32 AddVertex(const FVector& Position, const FVector& Normal, const FVector2D& UV);

	/**
	 * A triangle seen from the side Facing points to. Unreal draws a triangle whose
	 * Cross(B - A, C - A) points away from the viewer (UKismetProceduralMeshLibrary's box),
	 * so the order is chosen from Facing. Degenerate triangles are dropped.
	 */
	void AddTriangle(int32 A, int32 B, int32 C, const FVector& Facing);

	/** A quad A-B-C-D (in order around it), seen from Facing. */
	void AddQuad(int32 A, int32 B, int32 C, int32 D, const FVector& Facing);

	/** Bounds of the vertices (invalid when empty). */
	FBox GetBounds() const;
};

/** All parts of one table. */
struct FPtTableMesh
{
	TStaticArray<FPtMeshSection, PtTablePartCount> Parts;

	FPtMeshSection& operator[](EPtTablePart Part) { return Parts[static_cast<int32>(Part)]; }
	const FPtMeshSection& operator[](EPtTablePart Part) const { return Parts[static_cast<int32>(Part)]; }

	FBox GetBounds() const;
	int32 NumTriangles() const;
};

/** A point of a profile: (distance outwards, height) in cm, and whether its normal is split. */
struct FPtProfilePoint
{
	FVector2D P;
	/** A crease: the two segments meeting here keep their own normals. */
	bool bHard = true;
};

/**
 * The rounded rectangles a profile is swept along: offsets of the playing surface
 * rectangle (centre, half size in cm). At outward distance d the corner radius is
 * clamp(CornerRadius + d - CornerAt, 0, ...): the offset curves of one rounded corner,
 * sharp (mitred) for d <= CornerAt - CornerRadius, as the cushions must be.
 */
struct FPtTableOutline
{
	FVector2D Center = FVector2D::ZeroVector;
	FVector2D Half = FVector2D::ZeroVector;
	double CornerAt = 0.0;
	double CornerRadius = 0.0;
	int32 CornerSegments = 10;

	double RadiusAt(double Distance) const;
};

namespace PtTableMesh
{
	/**
	 * Sweep a profile around the table. The profile is a polyline of (distance outwards,
	 * height); its visible side is to the left when walking along it with distance to the
	 * right and height up (so a cushion face listed upwards from the cloth faces the
	 * playing surface). U runs along the outline, V along the profile, both in metres.
	 */
	void SweepAroundTable(FPtMeshSection& Out, const FPtTableOutline& Outline, TConstArrayView<FPtProfilePoint> Profile);

	/** An axis-aligned box rotated by Rotation about its centre; Skip faces by index (0 +X, 1 -X, 2 +Y, 3 -Y, 4 +Z, 5 -Z). */
	void AddBox(FPtMeshSection& Out, const FVector& Center, const FVector& HalfSize, const FQuat& Rotation = FQuat::Identity, uint8 SkipFaces = 0);

	/**
	 * A column whose horizontal cross-section is a rectangle of half size Half(z) at height z:
	 * a list of (z, half x, half y) rings from bottom to top, centred on Axis (x, y), capped.
	 */
	void AddLoft(FPtMeshSection& Out, const FVector2D& Axis, TConstArrayView<FVector> Rings);

	/**
	 * A plate between two polylines A and B of the same length, both in the plane through
	 * Origin spanned by U and V (2D points (u, v)), thickened by Thickness along Normal
	 * (centred on the plane). Closed: both faces, the ends and the two long edges.
	 */
	void AddRuledPlate(FPtMeshSection& Out, const FVector& Origin, const FVector& U, const FVector& V, const FVector& Normal,
		TConstArrayView<FVector2D> A, TConstArrayView<FVector2D> B, double Thickness);

	/** A truncated cone or cylinder from Base (radius R0) along Axis to radius R1, capped. */
	void AddCylinder(FPtMeshSection& Out, const FVector& Base, const FVector& Axis, double Height, double R0, double R1, int32 Segments = 24);

	/** A flat convex polygon (2D, counter-clockwise in the XY plane) raised Height above Z, at Center turned by Yaw degrees. */
	void AddInlay(FPtMeshSection& Out, const FVector& Center, double YawDegrees, TConstArrayView<FVector2D> Polygon, double Height);

	/** A round inlay (disc). */
	void AddDisc(FPtMeshSection& Out, const FVector& Center, double Radius, double Height, int32 Segments = 20);
}
