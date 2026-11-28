// Owner: C3 (tables and balls). The style presets of the procedural carom table.
//
// The playing surface, the cushion profile, the rail top height, the table height and the
// diamond positions always come from the server (FPtTableGeometry and its Carom block);
// a style decides everything around them: rail width and edge, apron height and profile,
// corners, diamonds' shape, base (legs or pedestals), lamp, and the look of every part.
// UPtTableSubsystem::SetCaromStyle switches between them; APtTableActor rebuilds the
// table from the chosen one. Lengths are in metres, like the geometry.
//
// Presets (ids are stable, display names are for menus):
//   tournament          "Tournament"               plain match table: dark wood, six legs, canopy lamp
//   black_ash_fluted    "Black ash, fluted legs"   cerused black ash, bullnose rail, fluted fin legs
//   anthracite_curved   "Anthracite curved apron"  anthracite powder coat, pillow apron, three pedestals
//   black_frame_v_legs  "Black frame, V legs"      black frame, flat apron, two V legs per long side
// The cloth is a separate choice (blue, green, grey); each style has a default.

#pragma once

#include "CoreMinimal.h"
#include "Containers/StaticArray.h"

/** What a surface is made of: picks the parent material (Scripts/import_table_materials.py). */
enum class EPtSurfaceKind : uint8
{
	/** M_PtCloth: colour with the fabric's fine variation. */
	Cloth,
	/** M_PtWood: base and grain colour mixed by the wood texture's grain. */
	Wood,
	/** M_PtPaint: paint, powder coat, plastic, rubber, metal. */
	Paint,
	/** M_PtEmissive: lamp diffusers, LED strips, displays. */
	Emissive,
};

/** The look of one part: parameters of its material. Colours are linear. */
struct POOLTOOLUE_API FPtSurfaceLook
{
	EPtSurfaceKind Kind = EPtSurfaceKind::Paint;
	FLinearColor Color = FLinearColor(0.02f, 0.02f, 0.02f);
	/** Wood: the colour where the grain mask is 1. */
	FLinearColor GrainColor = FLinearColor(0.02f, 0.02f, 0.02f);
	float Roughness = 0.5f;
	float Metallic = 0.0f;
	float Specular = 0.5f;
	/** Wood: luminance of the wood texture where the grain starts. */
	float GrainPivot = 0.3f;
	/** Wood: how sharply the grain shows; negative picks the dark grain lines. */
	float GrainContrast = 0.0f;
	/** Cloth and wood: texture repeats per metre. */
	float TextureScale = 1.0f;
	/** Emissive: strength of EmissiveColor (= Color). */
	float Emissive = 0.0f;
	/** Wood and paint: the clear coat (lacquer) amount, 0 for none, and how rough it is. */
	float Coat = 0.0f;
	float CoatRoughness = 0.15f;

	static FPtSurfaceLook Paint(const FLinearColor& InColor, float InRoughness, float InMetallic = 0.0f);
	static FPtSurfaceLook Wood(const FLinearColor& Base, const FLinearColor& Grain, float Pivot, float Contrast, float InRoughness, float Scale = 0.8f);
	static FPtSurfaceLook Cloth(const FLinearColor& InColor);
	static FPtSurfaceLook Glow(const FLinearColor& InColor, float Strength);

	/** This look under a clear coat (lacquer): Amount 0..1, a rougher coat for satin. */
	FPtSurfaceLook WithCoat(float Amount, float InCoatRoughness) const
	{
		FPtSurfaceLook Look = *this;
		Look.Coat = Amount;
		Look.CoatRoughness = InCoatRoughness;
		return Look;
	}
};

/** The parts of the carom table; each is one mesh section with one material. */
enum class EPtTablePart : uint8
{
	/** Bed and cushions (one cloth). */
	Cloth,
	/** Flat rail top. */
	Rail,
	/** The rail's outer edge where it differs from the rail (bullnose, pillow apron). */
	RailEdge,
	/** Apron (frame sides). */
	Apron,
	/** Thin metal lines: under the rail edge, along the long sides. */
	Trim,
	/** Strip along the cushion on the rail top carrying the diamonds. */
	Insert,
	Diamond,
	/** Corner posts and caps. */
	Corner,
	/** The closed bottom of the frame. */
	Underside,
	/** Legs, pedestals, V legs. */
	Leg,
	/** Posts, stretchers and cross members of the base. */
	LegTrim,
	/** Foot plates and levellers. */
	Foot,
	/** Slats under the apron between the legs. */
	Skirt,
	/** Lamp housing and suspension. */
	Lamp,
	/** The lamp's light-emitting side. */
	LampLight,
	/** Heater control panel. */
	Panel,
	/** Its display. */
	PanelDisplay,

	Count
};

inline constexpr int32 PtTablePartCount = static_cast<int32>(EPtTablePart::Count);

/** Name of a part, for logs and tests ("Cloth", "Rail", ...). */
POOLTOOLUE_API const TCHAR* PtTablePartName(EPtTablePart Part);

/** How the rail's outer edge runs into the apron. */
enum class EPtRailEdge : uint8
{
	/** Square frame, the edge rounded with EdgeRadius; the apron flush below it. */
	Rounded,
	/** A half-round strip of radius EdgeRadius around the rail; the apron set back below. */
	Bullnose,
	/** Rail and apron one convex curve bulging EdgeRadius outside the rail's edge. */
	Pillow,
};

enum class EPtTableBase : uint8
{
	/** Square legs, tapering towards the floor. */
	TaperedLegs,
	/** Legs of vertical fins flaring towards the floor, on foot plates. */
	FlutedLegs,
	/** Three trapezoid pedestals across the table with two stretchers. */
	Pedestals,
	/** Two V shapes of flat bars under each long side. */
	VLegs,
};

enum class EPtDiamondShape : uint8
{
	Round,
	/** Long axis along the rail. */
	Rhombus,
};

enum class EPtLampStyle : uint8
{
	/** A flat box over the table with a glowing underside. */
	Canopy,
	/** A thin rectangular frame with an LED strip underneath. */
	Frame,
};

/** One style preset of the carom table. Lengths in metres. */
struct POOLTOOLUE_API FPtCaromStyle
{
	FName Id;
	FString DisplayName;
	/** The cloth this style comes with (PtCaromStyles::Cloths). */
	FName DefaultCloth;

	// -- Frame -------------------------------------------------------------------------
	/** Rail top outside the cushion. */
	double RailWidth = 0.10;
	/** From the rail top down to the apron's lower edge. */
	double ApronHeight = 0.20;
	EPtRailEdge RailEdge = EPtRailEdge::Rounded;
	/** Rounded: edge radius. Bullnose: radius of the half round. Pillow: bulge outside the rail. */
	double EdgeRadius = 0.012;
	/** Plan-view radius of the frame's corners at the rail's outer edge. */
	double CornerRadius = 0.03;
	/** Bullnose: how far the apron face sits behind the rail's outer edge. */
	double ApronSetback = 0.0;
	/** A thin metal line between the rail edge and the apron. */
	bool bTrimLine = false;
	/** Square posts at the corners, standing proud of the apron. */
	bool bCornerPosts = false;
	double CornerPostSize = 0.075;
	double CornerPostProud = 0.01;
	/** Width of a dark strip along the cushion on the rail top (0: none); the diamonds sit on it. */
	double InsertWidth = 0.0;
	/** A thin satin line along the middle of each long apron. */
	bool bSideLine = false;

	// -- Diamonds ----------------------------------------------------------------------
	EPtDiamondShape DiamondShape = EPtDiamondShape::Round;
	/** Diameter (round) or length along the rail (rhombus). */
	double DiamondSize = 0.012;

	// -- Base --------------------------------------------------------------------------
	EPtTableBase Base = EPtTableBase::TaperedLegs;
	/** 4 or 6 (two more in the middle of the long sides). */
	int32 LegCount = 6;
	/** Leg width at the top. */
	double LegSize = 0.12;
	/** Leg centre inside the apron's outer face. */
	double LegInset = 0.10;
	/** Slats under the long aprons between the legs, their lower ends on an arch. */
	bool bSkirt = false;
	/** A heater control panel under one long apron. */
	bool bHeaterPanel = false;

	// -- Lamp --------------------------------------------------------------------------
	EPtLampStyle Lamp = EPtLampStyle::Canopy;

	/** The look of every part (the Cloth entry's colour is replaced by the chosen cloth). */
	TStaticArray<FPtSurfaceLook, PtTablePartCount> Looks;

	const FPtSurfaceLook& Look(EPtTablePart Part) const { return Looks[static_cast<int32>(Part)]; }
	FPtSurfaceLook& Look(EPtTablePart Part) { return Looks[static_cast<int32>(Part)]; }
};

namespace PtCaromStyles
{
	/** Preset ids. */
	POOLTOOLUE_API extern const FName Tournament;
	POOLTOOLUE_API extern const FName BlackAshFluted;
	POOLTOOLUE_API extern const FName AnthraciteCurved;
	POOLTOOLUE_API extern const FName BlackFrameVLegs;

	/** Cloth names. */
	POOLTOOLUE_API extern const FName Blue;
	POOLTOOLUE_API extern const FName Green;
	POOLTOOLUE_API extern const FName Grey;

	/** Every preset; the first is the default. */
	POOLTOOLUE_API const TArray<FPtCaromStyle>& All();

	/** The preset with this id, or null. */
	POOLTOOLUE_API const FPtCaromStyle* Find(FName Id);

	/** The cloths a carom table can have: blue (tournament blue), green, grey. */
	POOLTOOLUE_API const TArray<FName>& Cloths();

	/** A cloth's colour (linear); unset for an unknown name. */
	POOLTOOLUE_API TOptional<FLinearColor> ClothColor(FName Cloth);
}
