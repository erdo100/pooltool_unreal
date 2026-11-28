// Owner: C6 (HUD). See PtHudSlate.h.

#include "HUD/PtHudSlate.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace PtHudStyle
{
	static FLinearColor Srgb(uint8 R, uint8 G, uint8 B, uint8 A = 255)
	{
		return FLinearColor::FromSRGBColor(FColor(R, G, B, A));
	}

	FLinearColor Panel() { return Srgb(23, 29, 38, 219); }
	FLinearColor PanelLine() { return Srgb(47, 58, 75); }
	FLinearColor Text() { return Srgb(223, 230, 238); }
	FLinearColor Dim() { return Srgb(141, 155, 176); }
	FLinearColor Blue() { return Srgb(78, 161, 255); }
	FLinearColor Orange() { return Srgb(255, 162, 58); }
	FLinearColor Violet() { return Srgb(180, 140, 255); }
}

namespace
{
	const FSlateBrush* WhiteBrush()
	{
		return FCoreStyle::Get().GetBrush("GenericWhiteBox");
	}

	void Line(FSlateWindowElementList& List, int32 Layer, const FGeometry& G, const FLinearColor& Color, float Thickness,
		const FVector2f& P0, const FVector2f& P1)
	{
		TArray<FVector2f> Points;
		Points.Add(P0);
		Points.Add(P1);
		FSlateDrawElement::MakeLines(List, Layer, G.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true,
			Thickness);
	}

	/** A circle (or an arc from Start to End radians) as a polyline. Dashed: every other piece. */
	void Arc(FSlateWindowElementList& List, int32 Layer, const FGeometry& G, const FLinearColor& Color, float Thickness,
		const FVector2f& Center, float Radius, float StartRad, float EndRad, int32 Segments, bool bDashed)
	{
		TArray<FVector2f> Points;
		for (int32 i = 0; i <= Segments; ++i)
		{
			const float T = StartRad + (EndRad - StartRad) * static_cast<float>(i) / static_cast<float>(Segments);
			Points.Add(Center + FVector2f(FMath::Cos(T), FMath::Sin(T)) * Radius);
		}
		if (!bDashed)
		{
			FSlateDrawElement::MakeLines(List, Layer, G.ToPaintGeometry(), Points, ESlateDrawEffect::None, Color, true,
				Thickness);
			return;
		}
		for (int32 i = 0; i + 1 <= Segments; i += 2)
		{
			TArray<FVector2f> Piece;
			Piece.Add(Points[i]);
			Piece.Add(Points[i + 1]);
			FSlateDrawElement::MakeLines(List, Layer, G.ToPaintGeometry(), Piece, ESlateDrawEffect::None, Color, true,
				Thickness);
		}
	}

	void Disc(FSlateWindowElementList& List, int32 Layer, const FGeometry& G, const FSlateBrush* Brush, const FLinearColor& Fill,
		const FVector2f& Center, float Radius)
	{
		FSlateDrawElement::MakeBox(List, Layer,
			G.ToPaintGeometry(FVector2f(Radius * 2.0f, Radius * 2.0f), FSlateLayoutTransform(Center - FVector2f(Radius, Radius))),
			Brush, ESlateDrawEffect::None, Fill);
	}
}

// ---------------------------------------------------------------------------------------------

void SPtEnglishDial::Construct(const FArguments& InArgs)
{
	A = InArgs._A;
	B = InArgs._B;
}

FVector2D SPtEnglishDial::ComputeDesiredSize(float /*LayoutScaleMultiplier*/) const
{
	return FVector2D(110.0, 110.0);
}

int32 SPtEnglishDial::OnPaint(const FPaintArgs& /*Args*/, const FGeometry& G, const FSlateRect& /*MyCullingRect*/,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& /*InWidgetStyle*/, bool /*bParentEnabled*/) const
{
	const FVector2f C = G.GetLocalSize() * 0.5f;
	const float R = 50.0f;
	const float AValue = FMath::Clamp(A.Get(0.0f), -1.0f, 1.0f);
	const float BValue = FMath::Clamp(B.Get(0.0f), -1.0f, 1.0f);
	const FVector2f Hit = C + FVector2f(-AValue * R, -BValue * R);

	Disc(Out, LayerId, G, &BallBrush, FLinearColor::FromSRGBColor(FColor(244, 241, 232)), C, R);
	const FLinearColor Axis(0.0f, 0.0f, 0.0f, 0.3f);
	Line(Out, LayerId + 1, G, Axis, 1.0f, C + FVector2f(-R, 0.0f), C + FVector2f(R, 0.0f));
	Line(Out, LayerId + 1, G, Axis, 1.0f, C + FVector2f(0.0f, -R), C + FVector2f(0.0f, R));

	// The tip outline (half the ball's radius), dashed, centred on the contact point.
	Arc(Out, LayerId + 2, G, FLinearColor(0.16f, 0.23f, 0.34f, 1.0f), 1.5f, Hit, R * 0.5f, 0.0f, UE_TWO_PI, 24, true);

	// The contact point: a ring and a cross, blue (never red or green).
	const FLinearColor Mark(0.114f, 0.373f, 0.816f, 1.0f);
	Arc(Out, LayerId + 3, G, Mark, 2.5f, Hit, 6.0f, 0.0f, UE_TWO_PI, 16, false);
	Line(Out, LayerId + 3, G, Mark, 2.5f, Hit + FVector2f(-9.0f, 0.0f), Hit + FVector2f(9.0f, 0.0f));
	Line(Out, LayerId + 3, G, Mark, 2.5f, Hit + FVector2f(0.0f, -9.0f), Hit + FVector2f(0.0f, 9.0f));
	return LayerId + 4;
}

// ---------------------------------------------------------------------------------------------

void SPtJackDial::Construct(const FArguments& InArgs)
{
	ThetaDegrees = InArgs._ThetaDegrees;
}

FVector2D SPtJackDial::ComputeDesiredSize(float /*LayoutScaleMultiplier*/) const
{
	return FVector2D(120.0, 92.0);
}

int32 SPtJackDial::OnPaint(const FPaintArgs& /*Args*/, const FGeometry& G, const FSlateRect& /*MyCullingRect*/,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& /*InWidgetStyle*/, bool /*bParentEnabled*/) const
{
	const FVector2f Pivot(104.0f, 46.0f);
	// The arc of the mockup: radius 90 about (21.5, 46), from the top to the bottom of the pivot's column.
	const FVector2f ArcCenter(21.5f, 46.0f);
	const float Half = FMath::Asin(36.0f / 90.0f);
	Arc(Out, LayerId, G, FLinearColor(0.1f, 0.15f, 0.23f, 1.0f), 2.0f, ArcCenter, 90.0f, -Half, Half, 24, false);

	// The cue, lying left of the ball and rotated about the ball by the elevation: its far end rises.
	const float Theta = FMath::DegreesToRadians(FMath::Clamp(ThetaDegrees.Get(0.0f), 0.0f, 90.0f));
	const FVector2f Dir(-FMath::Cos(Theta), -FMath::Sin(Theta));
	const FVector2f Butt = Pivot + Dir * 98.0f;
	const FVector2f Joint = Pivot + Dir * 90.0f;
	Line(Out, LayerId + 1, G, FLinearColor(0.807f, 0.558f, 0.254f, 1.0f), 6.0f, Butt, Pivot);
	Line(Out, LayerId + 2, G, FLinearColor(0.147f, 0.238f, 0.386f, 1.0f), 6.0f, Butt, Joint);
	Disc(Out, LayerId + 3, G, &BallBrush, FLinearColor::FromSRGBColor(FColor(244, 241, 232)), Pivot, 8.0f);
	return LayerId + 4;
}

// ---------------------------------------------------------------------------------------------

void SPtPowerBar::Construct(const FArguments& InArgs)
{
	Fraction = InArgs._Fraction;
}

FVector2D SPtPowerBar::ComputeDesiredSize(float /*LayoutScaleMultiplier*/) const
{
	return FVector2D(100.0, 16.0);
}

int32 SPtPowerBar::OnPaint(const FPaintArgs& /*Args*/, const FGeometry& G, const FSlateRect& /*MyCullingRect*/,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& /*InWidgetStyle*/, bool /*bParentEnabled*/) const
{
	const FVector2f Size = G.GetLocalSize();
	const float F = FMath::Clamp(Fraction.Get(0.0f), 0.0f, 1.0f);
	const float FillW = Size.X * F;

	FSlateDrawElement::MakeBox(Out, LayerId, G.ToPaintGeometry(), &TrackBrush, ESlateDrawEffect::None, FLinearColor::FromSRGBColor(FColor(58, 69, 88)));
	if (FillW > 1.0f)
	{
		// blue (#4ea1ff) to violet (#b48cff), as in the mockup.
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2D(0.0, 0.0), FColor(78, 161, 255)));
		Stops.Add(FSlateGradientStop(FVector2D(FillW, 0.0), FColor(180, 140, 255)));
		FSlateDrawElement::MakeGradient(Out, LayerId + 1, G.ToPaintGeometry(FVector2f(FillW, Size.Y), FSlateLayoutTransform()),
			Stops, Orient_Vertical, ESlateDrawEffect::None, FVector4f(3.0f, 3.0f, 3.0f, 3.0f));
	}
	// The marker: a white bar at the value, so the number can be read off without the colour.
	const float MarkerX = FMath::Clamp(FillW - 1.0f, 0.0f, FMath::Max(0.0f, Size.X - 2.0f));
	FSlateDrawElement::MakeBox(Out, LayerId + 2,
		G.ToPaintGeometry(FVector2f(2.0f, Size.Y), FSlateLayoutTransform(FVector2f(MarkerX, 0.0f))), WhiteBrush(),
		ESlateDrawEffect::None, FLinearColor::White);
	return LayerId + 3;
}

// ---------------------------------------------------------------------------------------------

void SPtHudIcon::Construct(const FArguments& InArgs)
{
	Icon = InArgs._Icon;
	Color = InArgs._Color;
}

FVector2D SPtHudIcon::ComputeDesiredSize(float /*LayoutScaleMultiplier*/) const
{
	return Icon == EPtHudIcon::Active ? FVector2D(10.0, 12.0) : FVector2D(14.0, 13.0);
}

int32 SPtHudIcon::OnPaint(const FPaintArgs& /*Args*/, const FGeometry& G, const FSlateRect& /*MyCullingRect*/,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& /*InWidgetStyle*/, bool /*bParentEnabled*/) const
{
	const FVector2f Size = G.GetLocalSize();
	if (Icon == EPtHudIcon::Active)
	{
		// Filled triangle pointing right, drawn as columns.
		const float W = Size.X;
		const float H = Size.Y;
		const int32 Columns = FMath::Max(2, FMath::CeilToInt(W));
		for (int32 i = 0; i < Columns; ++i)
		{
			const float X = static_cast<float>(i) + 0.5f;
			const float HalfHeight = (H * 0.5f) * (1.0f - X / W);
			Line(Out, LayerId, G, Color, 1.2f, FVector2f(X, H * 0.5f - HalfHeight), FVector2f(X, H * 0.5f + HalfHeight));
		}
	}
	else
	{
		const float W = Size.X;
		const float H = Size.Y;
		TArray<FVector2f> Outline;
		Outline.Add(FVector2f(W * 0.5f, 1.0f));
		Outline.Add(FVector2f(W - 1.0f, H - 1.0f));
		Outline.Add(FVector2f(1.0f, H - 1.0f));
		Outline.Add(FVector2f(W * 0.5f, 1.0f));
		FSlateDrawElement::MakeLines(Out, LayerId, G.ToPaintGeometry(), Outline, ESlateDrawEffect::None, Color, true, 1.6f);
		Line(Out, LayerId, G, Color, 1.6f, FVector2f(W * 0.5f, H * 0.38f), FVector2f(W * 0.5f, H * 0.66f));
		Line(Out, LayerId, G, Color, 1.6f, FVector2f(W * 0.5f, H * 0.8f), FVector2f(W * 0.5f, H * 0.84f));
	}
	return LayerId + 1;
}
