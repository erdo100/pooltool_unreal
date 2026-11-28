// Owner: C3 (tables and balls). The carom table's style presets; see PtCaromStyle.h.
//
// Three presets follow reference photos of real match tables (kept outside the repository);
// their names describe the look only. Proportions: playing surface 2.84 x 1.42 m and cushion
// from pooltool, rail top 4.5 cm above the cloth (A5), cloth 70.8 cm above the floor; outer
// sizes about 3.1 to 3.2 m by 1.7 to 1.8 m as on match tables.

#include "Table/PtCaromStyle.h"

namespace
{
	FLinearColor Srgb(uint8 R, uint8 G, uint8 B)
	{
		return FLinearColor::FromSRGBColor(FColor(R, G, B));
	}

	void FillAll(FPtCaromStyle& Style, const FPtSurfaceLook& Look)
	{
		for (int32 Index = 0; Index < PtTablePartCount; ++Index)
		{
			Style.Looks[Index] = Look;
		}
	}

	FPtCaromStyle MakeTournament()
	{
		FPtCaromStyle Style;
		Style.Id = PtCaromStyles::Tournament;
		Style.DisplayName = TEXT("Tournament");
		Style.DefaultCloth = PtCaromStyles::Blue;
		Style.RailWidth = 0.10;
		Style.ApronHeight = 0.20;
		Style.RailEdge = EPtRailEdge::Rounded;
		Style.EdgeRadius = 0.014;
		Style.CornerRadius = 0.035;
		Style.DiamondShape = EPtDiamondShape::Rhombus;
		Style.DiamondSize = 0.026;
		Style.Base = EPtTableBase::TaperedLegs;
		Style.LegCount = 6;
		Style.LegSize = 0.13;
		Style.LegInset = 0.11;
		Style.Lamp = EPtLampStyle::Canopy;

		// Dark walnut under a satin lacquer: the light parts of the wood texture lift the base
		// colour; the coat gives the soft reflection of the lamp along the rail.
		const FPtSurfaceLook Walnut = FPtSurfaceLook::Wood(Srgb(58, 33, 19), Srgb(112, 68, 38), 0.30f, 3.0f, 0.5f).WithCoat(0.65f, 0.16f);
		FillAll(Style, Walnut);
		Style.Look(EPtTablePart::Diamond) = FPtSurfaceLook::Paint(Srgb(236, 230, 214), 0.35f).WithCoat(0.8f, 0.05f); // mother of pearl
		Style.Look(EPtTablePart::Underside) = FPtSurfaceLook::Paint(Srgb(14, 12, 11), 0.9f);
		Style.Look(EPtTablePart::Foot) = FPtSurfaceLook::Paint(Srgb(16, 16, 16), 0.5f);
		Style.Look(EPtTablePart::LegTrim) = FPtSurfaceLook::Paint(Srgb(16, 16, 16), 0.5f);
		Style.Look(EPtTablePart::Lamp) = FPtSurfaceLook::Paint(Srgb(34, 34, 36), 0.5f, 0.2f);
		Style.Look(EPtTablePart::LampLight) = FPtSurfaceLook::Glow(FLinearColor(1.0f, 0.95f, 0.88f), 6.0f);
		return Style;
	}

	FPtCaromStyle MakeBlackAshFluted()
	{
		FPtCaromStyle Style;
		Style.Id = PtCaromStyles::BlackAshFluted;
		Style.DisplayName = TEXT("Black ash, fluted legs");
		Style.DefaultCloth = PtCaromStyles::Grey;
		Style.RailWidth = 0.115;
		Style.ApronHeight = 0.245;
		Style.RailEdge = EPtRailEdge::Bullnose;
		Style.EdgeRadius = 0.022;
		Style.CornerRadius = 0.07;
		Style.ApronSetback = 0.014;
		Style.bTrimLine = true;
		Style.bCornerPosts = true;
		Style.CornerPostSize = 0.075;
		Style.CornerPostProud = 0.012;
		Style.DiamondShape = EPtDiamondShape::Round;
		Style.DiamondSize = 0.012;
		Style.Base = EPtTableBase::FlutedLegs;
		Style.LegCount = 6;
		Style.LegSize = 0.21;
		Style.LegInset = 0.20;
		Style.bSkirt = true;
		Style.bHeaterPanel = true;
		Style.Lamp = EPtLampStyle::Frame;

		// Black-stained ash, the open grain filled light gold (cerused): the dark lines of the
		// wood texture become gold; a finer grain than the walnut (more repeats per metre) and
		// an oiled, almost matt finish with a trace of coat.
		const FPtSurfaceLook Ash = FPtSurfaceLook::Wood(Srgb(11, 10, 9), Srgb(204, 178, 124), 0.25f, -12.0f, 0.6f, 2.2f).WithCoat(0.2f, 0.4f);
		const FPtSurfaceLook Bronze = FPtSurfaceLook::Paint(Srgb(40, 35, 30), 0.5f, 0.75f);
		FillAll(Style, Ash);
		Style.Look(EPtTablePart::RailEdge) = FPtSurfaceLook::Paint(Srgb(12, 12, 13), 0.62f);
		Style.Look(EPtTablePart::Trim) = FPtSurfaceLook::Paint(Srgb(160, 158, 152), 0.32f, 1.0f);
		Style.Look(EPtTablePart::Diamond) = FPtSurfaceLook::Paint(Srgb(218, 221, 225), 0.22f, 0.6f);
		Style.Look(EPtTablePart::Corner) = FPtSurfaceLook::Paint(Srgb(40, 42, 45), 0.45f, 0.6f);
		Style.Look(EPtTablePart::Underside) = FPtSurfaceLook::Paint(Srgb(10, 10, 10), 0.9f);
		Style.Look(EPtTablePart::Leg) = Bronze;
		Style.Look(EPtTablePart::LegTrim) = Bronze;
		Style.Look(EPtTablePart::Skirt) = Bronze;
		Style.Look(EPtTablePart::Foot) = FPtSurfaceLook::Paint(Srgb(58, 58, 60), 0.4f, 0.9f);
		Style.Look(EPtTablePart::Lamp) = FPtSurfaceLook::Paint(Srgb(14, 14, 14), 0.7f);
		Style.Look(EPtTablePart::LampLight) = FPtSurfaceLook::Glow(FLinearColor(1.0f, 0.78f, 0.52f), 9.0f);
		Style.Look(EPtTablePart::Panel) = FPtSurfaceLook::Paint(Srgb(176, 146, 86), 0.35f, 1.0f);
		Style.Look(EPtTablePart::PanelDisplay) = FPtSurfaceLook::Glow(FLinearColor(1.0f, 0.32f, 0.04f), 4.0f);
		return Style;
	}

	FPtCaromStyle MakeAnthraciteCurved()
	{
		FPtCaromStyle Style;
		Style.Id = PtCaromStyles::AnthraciteCurved;
		Style.DisplayName = TEXT("Anthracite curved apron");
		Style.DefaultCloth = PtCaromStyles::Blue;
		Style.RailWidth = 0.08;
		Style.ApronHeight = 0.205;
		Style.RailEdge = EPtRailEdge::Pillow;
		Style.EdgeRadius = 0.04;
		Style.CornerRadius = 0.11;
		Style.InsertWidth = 0.03;
		Style.bSideLine = true;
		Style.DiamondShape = EPtDiamondShape::Round;
		Style.DiamondSize = 0.011;
		Style.Base = EPtTableBase::Pedestals;
		Style.LegSize = 0.08;
		Style.Lamp = EPtLampStyle::Canopy;

		// Blue-grey anthracite in matt powder coat (rough, a little metallic), black panels.
		const FPtSurfaceLook Anthracite = FPtSurfaceLook::Paint(Srgb(66, 73, 84), 0.62f, 0.3f);
		FillAll(Style, Anthracite);
		Style.Look(EPtTablePart::Trim) = FPtSurfaceLook::Paint(Srgb(196, 198, 200), 0.3f, 1.0f);
		Style.Look(EPtTablePart::Insert) = FPtSurfaceLook::Paint(Srgb(10, 10, 11), 0.45f);
		Style.Look(EPtTablePart::Diamond) = FPtSurfaceLook::Paint(Srgb(242, 242, 242), 0.35f).WithCoat(0.8f, 0.05f);
		Style.Look(EPtTablePart::Underside) = FPtSurfaceLook::Paint(Srgb(12, 12, 13), 0.9f);
		Style.Look(EPtTablePart::Leg) = FPtSurfaceLook::Paint(Srgb(24, 24, 26), 0.55f, 0.2f);
		Style.Look(EPtTablePart::Lamp) = FPtSurfaceLook::Paint(Srgb(50, 55, 63), 0.5f, 0.35f);
		Style.Look(EPtTablePart::LampLight) = FPtSurfaceLook::Glow(FLinearColor(1.0f, 0.98f, 0.95f), 6.0f);
		return Style;
	}

	FPtCaromStyle MakeBlackFrameVLegs()
	{
		FPtCaromStyle Style;
		Style.Id = PtCaromStyles::BlackFrameVLegs;
		Style.DisplayName = TEXT("Black frame, V legs");
		Style.DefaultCloth = PtCaromStyles::Blue;
		Style.RailWidth = 0.095;
		Style.ApronHeight = 0.165;
		Style.RailEdge = EPtRailEdge::Rounded;
		Style.EdgeRadius = 0.008;
		Style.CornerRadius = 0.018;
		Style.DiamondShape = EPtDiamondShape::Round;
		Style.DiamondSize = 0.011;
		Style.Base = EPtTableBase::VLegs;
		Style.LegSize = 0.11;
		Style.LegInset = 0.15;
		Style.Lamp = EPtLampStyle::Canopy;

		const FPtSurfaceLook Black = FPtSurfaceLook::Paint(Srgb(15, 15, 16), 0.58f, 0.15f);
		FillAll(Style, Black);
		Style.Look(EPtTablePart::Rail) = FPtSurfaceLook::Paint(Srgb(17, 17, 18), 0.6f, 0.1f);
		Style.Look(EPtTablePart::Diamond) = FPtSurfaceLook::Paint(Srgb(238, 238, 238), 0.35f).WithCoat(0.8f, 0.05f);
		Style.Look(EPtTablePart::Underside) = FPtSurfaceLook::Paint(Srgb(10, 10, 10), 0.9f);
		Style.Look(EPtTablePart::Leg) = FPtSurfaceLook::Paint(Srgb(18, 18, 19), 0.55f, 0.25f);
		Style.Look(EPtTablePart::Foot) = FPtSurfaceLook::Paint(Srgb(24, 24, 24), 0.85f); // rubber
		Style.Look(EPtTablePart::Lamp) = FPtSurfaceLook::Paint(Srgb(20, 20, 21), 0.5f);
		Style.Look(EPtTablePart::LampLight) = FPtSurfaceLook::Glow(FLinearColor(1.0f, 0.98f, 0.95f), 7.0f);
		return Style;
	}
}

FPtSurfaceLook FPtSurfaceLook::Paint(const FLinearColor& InColor, float InRoughness, float InMetallic)
{
	FPtSurfaceLook Look;
	Look.Kind = EPtSurfaceKind::Paint;
	Look.Color = InColor;
	Look.Roughness = InRoughness;
	Look.Metallic = InMetallic;
	return Look;
}

FPtSurfaceLook FPtSurfaceLook::Wood(const FLinearColor& Base, const FLinearColor& Grain, float Pivot, float Contrast, float InRoughness, float Scale)
{
	FPtSurfaceLook Look;
	Look.Kind = EPtSurfaceKind::Wood;
	Look.Color = Base;
	Look.GrainColor = Grain;
	Look.GrainPivot = Pivot;
	Look.GrainContrast = Contrast;
	Look.Roughness = InRoughness;
	Look.TextureScale = Scale;
	return Look;
}

FPtSurfaceLook FPtSurfaceLook::Cloth(const FLinearColor& InColor)
{
	FPtSurfaceLook Look;
	Look.Kind = EPtSurfaceKind::Cloth;
	Look.Color = InColor;
	Look.Roughness = 0.88f;
	Look.Specular = 0.25f;
	Look.TextureScale = 6.0f;
	return Look;
}

FPtSurfaceLook FPtSurfaceLook::Glow(const FLinearColor& InColor, float Strength)
{
	FPtSurfaceLook Look;
	Look.Kind = EPtSurfaceKind::Emissive;
	Look.Color = InColor;
	Look.Emissive = Strength;
	Look.Roughness = 0.6f;
	return Look;
}

const TCHAR* PtTablePartName(EPtTablePart Part)
{
	switch (Part)
	{
	case EPtTablePart::Cloth: return TEXT("Cloth");
	case EPtTablePart::Rail: return TEXT("Rail");
	case EPtTablePart::RailEdge: return TEXT("RailEdge");
	case EPtTablePart::Apron: return TEXT("Apron");
	case EPtTablePart::Trim: return TEXT("Trim");
	case EPtTablePart::Insert: return TEXT("Insert");
	case EPtTablePart::Diamond: return TEXT("Diamond");
	case EPtTablePart::Corner: return TEXT("Corner");
	case EPtTablePart::Underside: return TEXT("Underside");
	case EPtTablePart::Leg: return TEXT("Leg");
	case EPtTablePart::LegTrim: return TEXT("LegTrim");
	case EPtTablePart::Foot: return TEXT("Foot");
	case EPtTablePart::Skirt: return TEXT("Skirt");
	case EPtTablePart::Lamp: return TEXT("Lamp");
	case EPtTablePart::LampLight: return TEXT("LampLight");
	case EPtTablePart::Panel: return TEXT("Panel");
	case EPtTablePart::PanelDisplay: return TEXT("PanelDisplay");
	default: return TEXT("?");
	}
}

namespace PtCaromStyles
{
	const FName Tournament(TEXT("tournament"));
	const FName BlackAshFluted(TEXT("black_ash_fluted"));
	const FName AnthraciteCurved(TEXT("anthracite_curved"));
	const FName BlackFrameVLegs(TEXT("black_frame_v_legs"));

	const FName Blue(TEXT("blue"));
	const FName Green(TEXT("green"));
	const FName Grey(TEXT("grey"));

	const TArray<FPtCaromStyle>& All()
	{
		static const TArray<FPtCaromStyle> Styles = {
			MakeTournament(),
			MakeBlackAshFluted(),
			MakeAnthraciteCurved(),
			MakeBlackFrameVLegs(),
		};
		return Styles;
	}

	const FPtCaromStyle* Find(FName Id)
	{
		return All().FindByPredicate([Id](const FPtCaromStyle& Style) { return Style.Id == Id; });
	}

	const TArray<FName>& Cloths()
	{
		static const TArray<FName> Names = {Blue, Green, Grey};
		return Names;
	}

	TOptional<FLinearColor> ClothColor(FName Cloth)
	{
		if (Cloth == Blue)
		{
			return Srgb(18, 84, 168); // tournament blue
		}
		if (Cloth == Green)
		{
			return Srgb(24, 108, 54);
		}
		if (Cloth == Grey)
		{
			return Srgb(98, 104, 112); // light cool grey
		}
		return {};
	}
}
