// Owner: C11 (ball in hand). See PtBallInHandMarker.h.

#include "BallInHand/PtBallInHandMarker.h"

#include "BallInHand/PtBallInHandArea.h"
#include "Components/SceneComponent.h"
#include "Core/PtUnits.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

const FLinearColor APtBallInHandMarker::FreeColor(0.0f, 0.38f, 1.0f);
const FLinearColor APtBallInHandMarker::BlockedColor(1.0f, 0.2f, 0.0f);
const FLinearColor APtBallInHandMarker::AreaColor(0.9f, 0.9f, 0.9f);
const FLinearColor APtBallInHandMarker::OriginColor(0.9f, 0.9f, 0.9f);
const FLinearColor APtBallInHandMarker::PickColor(1.0f, 1.0f, 1.0f);

static TAutoConsoleVariable<float> CVarPtBallInHandBrightness(TEXT("pt.BallInHand.MarkerBrightness"), 0.85f,
	TEXT("Emissive strength of the ball-in-hand marker (C11); read when a marker is spawned."));

namespace PtBallInHandMarkerDetail
{
	/** Every coloured shape lies on a slightly larger dark one, so it reads on any cloth. */
	const FLinearColor EdgeColor(0.0f, 0.0f, 0.0f);

	/** Sections: the coloured fill and its dark edge; SpotMesh holds free and blocked. */
	constexpr int32 FillSection = 0;
	constexpr int32 EdgeSection = 1;
	constexpr int32 FreeSection = 0;
	constexpr int32 BlockedSection = 1;
	constexpr int32 FreeEdgeSection = 2;
	constexpr int32 BlockedEdgeSection = 3;

	/** Heights above the cloth in cm, so the flat parts never fight with the cloth or each other. */
	constexpr double AreaLift = 0.06;
	constexpr double OriginLift = 0.10;
	constexpr double BlockerLift = 0.14;
	constexpr double SpotLift = 0.18;
	constexpr double PickLift = 0.18;
	/** The dark edge lies this far below its fill. */
	constexpr double EdgeDrop = 0.02;

	/** Ball-sized parts are built for a radius of 1: the edge is this wide in radii. */
	constexpr double BallEdge = 0.07;
	/** The area outline (world cm): line width and edge width. */
	constexpr double AreaLineWidth = 0.5;
	constexpr double AreaEdge = 0.25;

	/** Flat triangles on a horizontal plane, both sides (no material here is two-sided). */
	struct FFlatMesh
	{
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;
		FLinearColor Color = FLinearColor::White;

		/** A quad A-B-C-D (in order around it) at height Z. */
		void Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, double Z)
		{
			for (const double Side : {1.0, -1.0})
			{
				const int32 First = Vertices.Num();
				for (const FVector2D& Corner : {A, B, C, D})
				{
					Vertices.Add(FVector(Corner.X, Corner.Y, Z));
					Normals.Add(FVector(0.0, 0.0, Side));
					UVs.Add(FVector2D::ZeroVector);
					Colors.Add(Color);
				}
				if (Side > 0.0)
				{
					Triangles.Append({First, First + 1, First + 2, First, First + 2, First + 3});
				}
				else
				{
					Triangles.Append({First, First + 2, First + 1, First, First + 3, First + 2});
				}
			}
		}

		/** A ring sector between radii Inner and Outer from StartDeg to EndDeg. */
		void Annulus(double Inner, double Outer, double StartDeg, double EndDeg, int32 Segments, double Z)
		{
			for (int32 Index = 0; Index < Segments; ++Index)
			{
				const double A0 = FMath::DegreesToRadians(StartDeg + (EndDeg - StartDeg) * Index / Segments);
				const double A1 = FMath::DegreesToRadians(StartDeg + (EndDeg - StartDeg) * (Index + 1) / Segments);
				const FVector2D D0(FMath::Cos(A0), FMath::Sin(A0));
				const FVector2D D1(FMath::Cos(A1), FMath::Sin(A1));
				Quad(D0 * Inner, D0 * Outer, D1 * Outer, D1 * Inner, Z);
			}
		}

		/** A bar of this width from From to To. */
		void Bar(const FVector2D& From, const FVector2D& To, double Width, double Z)
		{
			const FVector2D Along = (To - From).GetSafeNormal();
			const FVector2D Side(-Along.Y * Width / 2.0, Along.X * Width / 2.0);
			Quad(From - Side, From + Side, To + Side, To - Side, Z);
		}

		void Commit(UProceduralMeshComponent* Mesh, int32 Section) const
		{
			Mesh->CreateMeshSection_LinearColor(Section, Vertices, Triangles, Normals, UVs, Colors, TArray<FProcMeshTangent>(), false);
		}
	};

	/** Coloured shapes, each on a dark one Grow larger all round. */
	struct FOutlined
	{
		FFlatMesh Fill;
		FFlatMesh Edge;
		double Grow = 0.0;
		double Lift = 0.0;

		FOutlined(const FLinearColor& Color, double InGrow, double InLift);

		void Annulus(double Inner, double Outer, double StartDeg, double EndDeg, int32 Segments)
		{
			Fill.Annulus(Inner, Outer, StartDeg, EndDeg, Segments, Lift);
			const bool bClosed = EndDeg - StartDeg >= 360.0 - 1e-9;
			const double Extend = bClosed ? 0.0 : FMath::RadiansToDegrees(Grow / FMath::Max(Inner, 1e-6));
			Edge.Annulus(FMath::Max(0.0, Inner - Grow), Outer + Grow, StartDeg - Extend, EndDeg + Extend, Segments, Lift - EdgeDrop);
		}

		void Bar(const FVector2D& From, const FVector2D& To, double Width)
		{
			Fill.Bar(From, To, Width, Lift);
			const FVector2D Along = (To - From).GetSafeNormal() * Grow;
			Edge.Bar(From - Along, To + Along, Width + 2.0 * Grow, Lift - EdgeDrop);
		}
	};

	/**
	 * The material of a part: the engine's opaque vertex colour material (the colour is in
	 * the vertices, so the dark edges stay dark); else its emissive mesh material, which
	 * blends additively and loses the edges.
	 */
	UMaterialInterface* MakeMaterial(UObject* Outer, const FLinearColor& Color)
	{
		if (GEngine == nullptr)
		{
			return nullptr;
		}
		if (GEngine->VertexColorMaterial != nullptr)
		{
			return GEngine->VertexColorMaterial;
		}
		UMaterialInterface* Base = GEngine->EmissiveMeshMaterial.Get();
		if (Base == nullptr)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Outer);
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		return Material;
	}

	/** A part's colour as written into the vertices. */
	FLinearColor Shade(const FLinearColor& Color)
	{
		const float Brightness = FMath::Clamp(CVarPtBallInHandBrightness.GetValueOnGameThread(), 0.0f, 1.0f);
		return FLinearColor(Color.R * Brightness, Color.G * Brightness, Color.B * Brightness, 1.0f);
	}

	FOutlined::FOutlined(const FLinearColor& Color, double InGrow, double InLift)
		: Grow(InGrow), Lift(InLift)
	{
		Fill.Color = Shade(Color);
		Edge.Color = EdgeColor;
	}

	/** Write fill and edge into two sections of Mesh with their materials. */
	void Commit(const FOutlined& Shapes, UProceduralMeshComponent* Mesh, int32 Fill, int32 Edge, UObject* Outer)
	{
		Shapes.Fill.Commit(Mesh, Fill);
		Mesh->SetMaterial(Fill, MakeMaterial(Outer, Shapes.Fill.Color));
		Shapes.Edge.Commit(Mesh, Edge);
		Mesh->SetMaterial(Edge, MakeMaterial(Outer, EdgeColor));
	}
}

APtBallInHandMarker::APtBallInHandMarker()
{
	PrimaryActorTick.bCanEverTick = false;
	SetCanBeDamaged(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SpotMesh = MakeMesh(TEXT("Spot"));
	BlockerMesh = MakeMesh(TEXT("Blocker"));
	OriginMesh = MakeMesh(TEXT("Origin"));
	PickMesh = MakeMesh(TEXT("Pick"));
	AreaMesh = MakeMesh(TEXT("Area"));
}

UProceduralMeshComponent* APtBallInHandMarker::MakeMesh(const TCHAR* Name)
{
	UProceduralMeshComponent* Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(Name);
	Mesh->SetupAttachment(RootComponent);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->bReceivesDecals = false;
	Mesh->SetUsingAbsoluteLocation(true);
	Mesh->SetUsingAbsoluteRotation(true);
	Mesh->SetUsingAbsoluteScale(true);
	Mesh->SetVisibility(false);
	return Mesh;
}

void APtBallInHandMarker::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	using namespace PtBallInHandMarkerDetail;

	// The ball-sized parts are built once for a radius of 1 and scaled to the ball.
	// Free: a closed ring.
	FOutlined Free(FreeColor, BallEdge, SpotLift);
	Free.Annulus(1.15, 1.5, 0.0, 360.0, 64);
	Free.Fill.Commit(SpotMesh, FreeSection);
	SpotMesh->SetMaterial(FreeSection, MakeMaterial(this, FreeColor));
	Free.Edge.Commit(SpotMesh, FreeEdgeSection);
	SpotMesh->SetMaterial(FreeEdgeSection, MakeMaterial(this, EdgeColor));

	// Blocked: the ring broken into dashes, and an X through the ball reaching past the ring.
	FOutlined Blocked(BlockedColor, BallEdge, SpotLift);
	constexpr int32 Dashes = 8;
	for (int32 Dash = 0; Dash < Dashes; ++Dash)
	{
		const double Start = 360.0 * Dash / Dashes + 360.0 / Dashes * 0.2;
		Blocked.Annulus(1.15, 1.5, Start, Start + 360.0 / Dashes * 0.6, 6);
	}
	const double Diagonal = 1.95 / UE_DOUBLE_SQRT_2;
	Blocked.Bar(FVector2D(-Diagonal, -Diagonal), FVector2D(Diagonal, Diagonal), 0.3);
	Blocked.Bar(FVector2D(-Diagonal, Diagonal), FVector2D(Diagonal, -Diagonal), 0.3);
	Blocked.Fill.Commit(SpotMesh, BlockedSection);
	SpotMesh->SetMaterial(BlockedSection, MakeMaterial(this, BlockedColor));
	Blocked.Edge.Commit(SpotMesh, BlockedEdgeSection);
	SpotMesh->SetMaterial(BlockedEdgeSection, MakeMaterial(this, EdgeColor));

	FOutlined Blocker(BlockedColor, BallEdge, BlockerLift);
	Blocker.Annulus(1.06, 1.24, 0.0, 360.0, 48);
	Commit(Blocker, BlockerMesh, FillSection, EdgeSection, this);

	FOutlined Origin(OriginColor, BallEdge * 0.6, OriginLift);
	constexpr int32 OriginDashes = 12;
	for (int32 Dash = 0; Dash < OriginDashes; ++Dash)
	{
		const double Start = 360.0 * Dash / OriginDashes;
		Origin.Annulus(1.0, 1.16, Start, Start + 360.0 / OriginDashes * 0.55, 3);
	}
	Commit(Origin, OriginMesh, FillSection, EdgeSection, this);

	// Pick: two thin rings, a target (no X, no single ring: it must not look free or blocked).
	FOutlined Pick(PickColor, BallEdge, PickLift);
	Pick.Annulus(1.16, 1.3, 0.0, 360.0, 64);
	Pick.Annulus(1.5, 1.64, 0.0, 360.0, 64);
	Commit(Pick, PickMesh, FillSection, EdgeSection, this);

	AreaMesh->SetMaterial(FillSection, MakeMaterial(this, AreaColor));
	AreaMesh->SetMaterial(EdgeSection, MakeMaterial(this, EdgeColor));
}

void APtBallInHandMarker::Place(UProceduralMeshComponent* Mesh, const TOptional<FVector>& BallLocation, double RadiusCm)
{
	if (!BallLocation.IsSet() || RadiusCm <= 0.0)
	{
		Mesh->SetVisibility(false);
		return;
	}
	// On the cloth under the ball: its centre is one radius above the cloth.
	const FVector& Centre = BallLocation.GetValue();
	Mesh->SetWorldLocationAndRotation(FVector(Centre.X, Centre.Y, Centre.Z - RadiusCm), FRotator::ZeroRotator);
	Mesh->SetWorldScale3D(FVector(RadiusCm, RadiusCm, 1.0));
	Mesh->SetVisibility(true);
}

void APtBallInHandMarker::ShowArea(const FPtBallInHandArea& Area)
{
	using namespace PtBallInHandMarkerDetail;
	AreaMesh->ClearAllMeshSections();
	if (!Area.IsValid() || Area.Kind == EPtBallInHandKind::Anywhere)
	{
		AreaMesh->SetVisibility(false);
		return;
	}
	// Built in world centimetres from pooltool's table points (the cloth is at Z = 0).
	auto ToWorld = [](double X, double Y) { return FVector2D(PtUnits::ToUnrealLocation(FPtVec2{X, Y}, 0.0)); };
	FOutlined Lines(AreaColor, AreaEdge, AreaLift);
	// The head string or the baulk line, across the whole surface.
	Lines.Bar(ToWorld(0.0, Area.LineY), ToWorld(Area.W, Area.LineY), AreaLineWidth);
	if (Area.Kind == EPtBallInHandKind::Semicircle)
	{
		// The D: the half circle on the head side of the baulk line (y <= LineY).
		constexpr int32 Segments = 48;
		for (int32 Index = 0; Index < Segments; ++Index)
		{
			const double A0 = UE_DOUBLE_PI + UE_DOUBLE_PI * Index / Segments;
			const double A1 = UE_DOUBLE_PI + UE_DOUBLE_PI * (Index + 1) / Segments;
			const FVector2D P0 = ToWorld(Area.Center.X + Area.Radius * FMath::Cos(A0), Area.Center.Y + Area.Radius * FMath::Sin(A0));
			const FVector2D P1 = ToWorld(Area.Center.X + Area.Radius * FMath::Cos(A1), Area.Center.Y + Area.Radius * FMath::Sin(A1));
			// Lengthened a little so neighbouring bars close the joints.
			const FVector2D Along = (P1 - P0).GetSafeNormal() * (AreaLineWidth / 2.0);
			Lines.Bar(P0 - Along, P1 + Along, AreaLineWidth);
		}
	}
	Lines.Fill.Commit(AreaMesh, FillSection);
	Lines.Edge.Commit(AreaMesh, EdgeSection);
	AreaMesh->SetWorldLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	AreaMesh->SetWorldScale3D(FVector::OneVector);
	AreaMesh->SetVisibility(true);
}

void APtBallInHandMarker::ShowSpot(const FVector& BallLocation, double RadiusCm, bool bFree)
{
	using namespace PtBallInHandMarkerDetail;
	Place(SpotMesh, BallLocation, RadiusCm);
	SpotMesh->SetMeshSectionVisible(FreeSection, bFree);
	SpotMesh->SetMeshSectionVisible(FreeEdgeSection, bFree);
	SpotMesh->SetMeshSectionVisible(BlockedSection, !bFree);
	SpotMesh->SetMeshSectionVisible(BlockedEdgeSection, !bFree);
	bShowingFree = bFree;
}

void APtBallInHandMarker::ShowBlocker(const TOptional<FVector>& BallLocation, double RadiusCm)
{
	Place(BlockerMesh, BallLocation, RadiusCm);
}

void APtBallInHandMarker::ShowOrigin(const TOptional<FVector>& BallLocation, double RadiusCm)
{
	Place(OriginMesh, BallLocation, RadiusCm);
}

void APtBallInHandMarker::ShowPick(const TOptional<FVector>& BallLocation, double RadiusCm)
{
	Place(PickMesh, BallLocation, RadiusCm);
}

void APtBallInHandMarker::HideAll()
{
	for (UProceduralMeshComponent* Mesh : {SpotMesh.Get(), BlockerMesh.Get(), OriginMesh.Get(), PickMesh.Get(), AreaMesh.Get()})
	{
		if (Mesh != nullptr)
		{
			Mesh->SetVisibility(false);
		}
	}
}

bool APtBallInHandMarker::IsSpotVisible() const
{
	return SpotMesh != nullptr && SpotMesh->IsVisible();
}

bool APtBallInHandMarker::IsShowingFree() const
{
	return IsSpotVisible() && bShowingFree;
}

bool APtBallInHandMarker::IsShowingBlocked() const
{
	return IsSpotVisible() && !bShowingFree;
}

bool APtBallInHandMarker::IsAreaVisible() const
{
	return AreaMesh != nullptr && AreaMesh->IsVisible();
}

bool APtBallInHandMarker::IsBlockerVisible() const
{
	return BlockerMesh != nullptr && BlockerMesh->IsVisible();
}

bool APtBallInHandMarker::IsOriginVisible() const
{
	return OriginMesh != nullptr && OriginMesh->IsVisible();
}

bool APtBallInHandMarker::IsPickVisible() const
{
	return PickMesh != nullptr && PickMesh->IsVisible();
}
