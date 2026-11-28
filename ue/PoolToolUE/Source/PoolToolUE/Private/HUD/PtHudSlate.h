// Owner: C6 (HUD). The small Slate widgets the HUD draws itself: the English (contact point)
// dial, the jack (cue elevation) gauge, the power bar and two icons. Everything else in the HUD
// is stock Slate (see PtHudWidget.cpp).

#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/SLeafWidget.h"

namespace PtHudStyle
{
	// The mockup's palette (ue/mockups/hud.html). Meaning is never carried by colour alone:
	// blue, violet and orange are told apart by symbol and word as well.
	FLinearColor Panel();
	FLinearColor PanelLine();
	FLinearColor Text();
	FLinearColor Dim();
	FLinearColor Blue();
	FLinearColor Orange();
	FLinearColor Violet();
}

/** The cue ball seen from the cue: a disc, a cross, the tip outline (dashed) and the contact point. */
class SPtEnglishDial : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPtEnglishDial)
	{
	}
	/** Side spin a, -1 to 1 (+1 the ball's left side, drawn left). */
	SLATE_ATTRIBUTE(float, A)
	/** Top and bottom b, -1 to 1 (+1 the top). */
	SLATE_ATTRIBUTE(float, B)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	TAttribute<float> A;
	TAttribute<float> B;
	FSlateRoundedBoxBrush BallBrush{FLinearColor::White, 50.0f, FLinearColor(0, 0, 0, 0.45f), 1.0f};
};

/** The cue elevation: an arc, the cue at its angle and the ball under its tip. */
class SPtJackDial : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPtJackDial)
	{
	}
	/** Elevation in degrees. */
	SLATE_ATTRIBUTE(float, ThetaDegrees)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	TAttribute<float> ThetaDegrees;
	FSlateRoundedBoxBrush BallBrush{FLinearColor::White, 8.0f, FLinearColor(0, 0, 0, 0.45f), 1.0f};
};

/** A blue-to-violet fill on grey with a white marker at the value. */
class SPtPowerBar : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPtPowerBar)
	{
	}
	/** 0 to 1. */
	SLATE_ATTRIBUTE(float, Fraction)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	TAttribute<float> Fraction;
	FSlateRoundedBoxBrush TrackBrush{FLinearColor::White, 3.0f};
};

enum class EPtHudIcon : uint8
{
	/** Filled triangle pointing right: the active player. */
	Active,
	/** Outlined triangle with an exclamation mark: ball in hand. */
	Warning,
};

class SPtHudIcon : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPtHudIcon) : _Icon(EPtHudIcon::Active), _Color(FLinearColor::White)
	{
	}
	SLATE_ARGUMENT(EPtHudIcon, Icon)
	SLATE_ARGUMENT(FLinearColor, Color)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	EPtHudIcon Icon = EPtHudIcon::Active;
	FLinearColor Color = FLinearColor::White;
};
