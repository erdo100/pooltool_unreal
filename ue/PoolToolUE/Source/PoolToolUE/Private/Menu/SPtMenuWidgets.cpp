// Owner: C7 (menus and settings). See SPtMenuWidgets.h.

#include "Menu/SPtMenuWidgets.h"

#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace PtMenuStyle
{
	FLinearColor Rgb(uint32 Value, float Alpha)
	{
		FLinearColor Colour = FLinearColor::FromSRGBColor(FColor((Value >> 16) & 0xFF, (Value >> 8) & 0xFF, Value & 0xFF));
		Colour.A = Alpha;
		return Colour;
	}

	FLinearColor Text() { return Rgb(0xdfe6ee); }
	FLinearColor Dim() { return Rgb(0x8d9bb0); }
	FLinearColor Blue() { return Rgb(0x4ea1ff); }
	FLinearColor Orange() { return Rgb(0xffa23a); }
	FLinearColor Panel() { return Rgb(0x171d26, 0.92f); }

	FSlateFontInfo Body()
	{
		return FCoreStyle::GetDefaultFontStyle("Regular", 10);
	}

	FSlateFontInfo Bold()
	{
		return FCoreStyle::GetDefaultFontStyle("Bold", 10);
	}

	const FSlateBrush* PanelBrush()
	{
		static const FSlateRoundedBoxBrush Brush(Rgb(0x171d26, 0.92f), 6.0f, Rgb(0x2f3a4b), 1.0f);
		return &Brush;
	}

	const FSlateBrush* RowBrush(bool bFocused, bool bHovered)
	{
		static const FSlateRoundedBoxBrush Normal(Rgb(0x1e2632), 5.0f, Rgb(0x2f3a4b), 1.0f);
		static const FSlateRoundedBoxBrush Hovered(Rgb(0x28344a), 5.0f, Rgb(0x2f3a4b), 1.0f);
		static const FSlateRoundedBoxBrush Focused(Rgb(0x233149), 5.0f, Rgb(0x4ea1ff), 2.0f);
		return bFocused ? &Focused : (bHovered ? &Hovered : &Normal);
	}

	const FSlateBrush* FillBrush(const FLinearColor& Colour)
	{
		// Few distinct colours are used; one brush each, kept for the program's lifetime.
		static TMap<uint32, TUniquePtr<FSlateColorBrush>> Brushes;
		const uint32 Key = Colour.ToFColor(false).DWColor();
		TUniquePtr<FSlateColorBrush>& Slot = Brushes.FindOrAdd(Key);
		if (!Slot.IsValid())
		{
			Slot = MakeUnique<FSlateColorBrush>(Colour);
		}
		return Slot.Get();
	}

	const FSlateBrush* CheckOnBrush()
	{
		static const FSlateRoundedBoxBrush Brush(Rgb(0x4ea1ff), 3.0f, Rgb(0x4ea1ff), 1.0f);
		return &Brush;
	}

	const FSlateBrush* CheckOffBrush()
	{
		static const FSlateRoundedBoxBrush Brush(Rgb(0x10151c), 3.0f, Rgb(0x8d9bb0), 1.0f);
		return &Brush;
	}
}

// ------------------------------------------------------------------------------------
// SPtRow

void SPtRow::InitRow(TSharedRef<SWidget> Inner, const TAttribute<bool>& Enabled, const FText& InDescription, float MinHeight)
{
	Description = InDescription;
	if (Enabled.IsSet())
	{
		SetEnabled(Enabled);
	}
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage_Lambda([this]() { return PtMenuStyle::RowBrush(HasKeyboardFocus(), IsHovered() && IsEnabled()); })
		.Padding(FMargin(0.0f))
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			.Padding(FMargin(12.0f, 6.0f))
			[
				SNew(SBox)
				.MinDesiredHeight(MinHeight)
				.VAlign(VAlign_Center)
				[
					Inner
				]
			]
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			[
				SNew(SBox)
				.WidthOverride(4.0f)
				.Visibility_Lambda([this]() { return HasKeyboardFocus() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				[
					SNew(SBorder)
					.BorderImage(PtMenuStyle::FillBrush(PtMenuStyle::Blue()))
				]
			]
		]
	];
}

FSlateColor SPtRow::TextColour() const
{
	return IsEnabled() ? FSlateColor(PtMenuStyle::Text()) : FSlateColor(PtMenuStyle::Dim());
}

FReply SPtRow::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (!IsEnabled())
	{
		return FReply::Unhandled();
	}
	if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		Activate();
		return FReply::Handled();
	}
	if (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left)
	{
		return Step(-1) ? FReply::Handled() : FReply::Unhandled();
	}
	if (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right)
	{
		return Step(+1) ? FReply::Handled() : FReply::Unhandled();
	}
	return FReply::Unhandled();
}

FReply SPtRow::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !IsEnabled())
	{
		return FReply::Unhandled();
	}
	bPressed = true;
	return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse).CaptureMouse(AsShared());
}

FReply SPtRow::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || !bPressed)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	if (MyGeometry.IsUnderLocation(MouseEvent.GetScreenSpacePosition()) && IsEnabled())
	{
		Click(MouseEvent.GetScreenSpacePosition());
	}
	return FReply::Handled().ReleaseMouseCapture();
}

// ------------------------------------------------------------------------------------
// SPtButton

void SPtButton::Construct(const FArguments& InArgs)
{
	OnClicked = InArgs._OnClicked;
	Label = InArgs._Label;
	TSharedRef<SVerticalBox> Inner = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock)
			.Text(InArgs._Label)
			.Font(InArgs._Bold ? PtMenuStyle::Bold() : PtMenuStyle::Body())
			.ColorAndOpacity_Lambda([this]() { return TextColour(); })
		];
	if (!InArgs._Subtitle.IsEmpty())
	{
		Inner->AddSlot().AutoHeight()
		[
			SNew(STextBlock)
			.Text(InArgs._Subtitle)
			.Font(PtMenuStyle::Body())
			.ColorAndOpacity(PtMenuStyle::Dim())
			.AutoWrapText(true)
		];
	}
	InitRow(Inner, InArgs._Enabled, InArgs._Description, 0.0f);
}

void SPtButton::Activate()
{
	if (IsEnabled())
	{
		OnClicked.ExecuteIfBound();
	}
}

// ------------------------------------------------------------------------------------
// SPtChoice

void SPtChoice::Construct(const FArguments& InArgs)
{
	Label = InArgs._Label;
	Options = InArgs._Options;
	Selected = InArgs._Selected;
	OnChanged = InArgs._OnChanged;
	TSharedRef<SHorizontalBox> Inner = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(InArgs._LabelWidth)
			[
				SNew(STextBlock)
				.Text(InArgs._Label)
				.Font(PtMenuStyle::Body())
				.ColorAndOpacity_Lambda([this]() { return TextColour(); })
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
		[
			SAssignNew(ValueArea, SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("<"))).Font(PtMenuStyle::Bold()).ColorAndOpacity(PtMenuStyle::Blue())
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return GetValueText(); })
				.Font(PtMenuStyle::Bold())
				.ColorAndOpacity_Lambda([this]() { return TextColour(); })
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(STextBlock).Text(FText::FromString(TEXT(">"))).Font(PtMenuStyle::Bold()).ColorAndOpacity(PtMenuStyle::Blue())
			]
		];
	InitRow(Inner, InArgs._Enabled, InArgs._Description, 0.0f);
}

FText SPtChoice::GetValueText() const
{
	const int32 Index = Selected.Get();
	return Options.IsValidIndex(Index) ? Options[Index] : FText::GetEmpty();
}

bool SPtChoice::Step(int32 Delta)
{
	if (Options.Num() == 0 || !IsEnabled())
	{
		return false;
	}
	const int32 Count = Options.Num();
	const int32 Next = ((Selected.Get() + Delta) % Count + Count) % Count;
	OnChanged.ExecuteIfBound(Next);
	return true;
}

void SPtChoice::Click(const FVector2D& ScreenPosition)
{
	if (ValueArea.IsValid())
	{
		const FGeometry& Area = ValueArea->GetCachedGeometry();
		const FVector2D Local = Area.AbsoluteToLocal(ScreenPosition);
		Step(Local.X < Area.GetLocalSize().X * 0.5 ? -1 : +1);
		return;
	}
	Step(+1);
}

// ------------------------------------------------------------------------------------
// SPtToggle

void SPtToggle::Construct(const FArguments& InArgs)
{
	Label = InArgs._Label;
	Checked = InArgs._IsChecked;
	OnChanged = InArgs._OnChanged;
	TSharedRef<SHorizontalBox> Inner = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(InArgs._LabelWidth)
			[
				SNew(STextBlock)
				.Text(InArgs._Label)
				.Font(PtMenuStyle::Body())
				.ColorAndOpacity_Lambda([this]() { return TextColour(); })
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(14.0f).HeightOverride(14.0f)
			[
				SNew(SBorder)
				.BorderImage_Lambda([this]() { return Checked.Get() ? PtMenuStyle::CheckOnBrush() : PtMenuStyle::CheckOffBrush(); })
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return Checked.Get() ? NSLOCTEXT("PtMenu", "On", "On") : NSLOCTEXT("PtMenu", "Off", "Off"); })
			.Font(PtMenuStyle::Bold())
			.ColorAndOpacity_Lambda([this]() { return Checked.Get() ? FSlateColor(PtMenuStyle::Blue()) : FSlateColor(PtMenuStyle::Dim()); })
		];
	InitRow(Inner, InArgs._Enabled, InArgs._Description, 0.0f);
}

void SPtToggle::Activate()
{
	if (IsEnabled())
	{
		OnChanged.ExecuteIfBound(!Checked.Get());
	}
}

bool SPtToggle::Step(int32 Delta)
{
	if (!IsEnabled())
	{
		return false;
	}
	const bool bWant = Delta > 0;
	if (bWant != Checked.Get())
	{
		OnChanged.ExecuteIfBound(bWant);
	}
	return true;
}

// ------------------------------------------------------------------------------------
// SPtSlider

void SPtSlider::Construct(const FArguments& InArgs)
{
	Label = InArgs._Label;
	Value = InArgs._Value;
	EnabledWhen = InArgs._Enabled;
	StepSize = FMath::Max(InArgs._StepSize, 0.01f);
	OnChanged = InArgs._OnChanged;
	TSharedRef<SHorizontalBox> Inner = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox).WidthOverride(InArgs._LabelWidth)
			[
				SNew(STextBlock)
				.Text(InArgs._Label)
				.Font(PtMenuStyle::Body())
				.ColorAndOpacity_Lambda([this]() { return TextColour(); })
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(0.0f, 0.0f, 10.0f, 0.0f)
		[
			SAssignNew(Track, SBox).HeightOverride(10.0f)
			[
				SNew(SBorder)
				.BorderImage(PtMenuStyle::CheckOffBrush())
				.Padding(FMargin(1.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([this]() { return GetValue(); }))
					[
						SNew(SBorder)
						.Padding(FMargin(0.0f))
						.BorderImage_Lambda([this]() { return PtMenuStyle::FillBrush(IsActive() ? PtMenuStyle::Blue() : PtMenuStyle::Dim()); })
					]
					+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([this]() { return 1.0f - GetValue(); }))
					[
						SNullWidget::NullWidget
					]
				]
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(44.0f).HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("%d %%"), FMath::RoundToInt(GetValue() * 100.0f))); })
				.Font(PtMenuStyle::Bold())
				.ColorAndOpacity_Lambda([this]() { return TextColour(); })
			]
		];
	InitRow(Inner, InArgs._Enabled, InArgs._Description, 0.0f);
}

void SPtSlider::Change(float NewValue)
{
	const float Clamped = FMath::Clamp(NewValue, 0.0f, 1.0f);
	if (!FMath::IsNearlyEqual(Clamped, GetValue(), 1e-4f))
	{
		OnChanged.ExecuteIfBound(Clamped);
	}
}

bool SPtSlider::Step(int32 Delta)
{
	if (!IsActive())
	{
		return false;
	}
	// Snap to the step grid, so 0.8 goes to 0.85 and a dragged 0.83 to 0.85 too.
	const float Steps = GetValue() / StepSize;
	const float Next = (Delta > 0 ? FMath::FloorToFloat(Steps + 1e-3f) + 1.0f : FMath::CeilToFloat(Steps - 1e-3f) - 1.0f) * StepSize;
	Change(Next);
	return true;
}

bool SPtSlider::IsOnTrack(const FVector2D& ScreenPosition) const
{
	if (!Track.IsValid())
	{
		return false;
	}
	const FGeometry& Area = Track->GetCachedGeometry();
	const FVector2D Local = Area.AbsoluteToLocal(ScreenPosition);
	return Local.X >= -8.0 && Local.X <= Area.GetLocalSize().X + 8.0;
}

void SPtSlider::SetFromScreen(const FVector2D& ScreenPosition)
{
	const FGeometry& Area = Track->GetCachedGeometry();
	const double Width = Area.GetLocalSize().X;
	if (Width <= 1.0)
	{
		return;
	}
	const double Fraction = Area.AbsoluteToLocal(ScreenPosition).X / Width;
	Change(FMath::RoundToFloat(static_cast<float>(Fraction) * 100.0f) / 100.0f);
}

void SPtSlider::Click(const FVector2D& ScreenPosition)
{
	if (IsActive() && IsOnTrack(ScreenPosition))
	{
		SetFromScreen(ScreenPosition);
	}
}

FReply SPtSlider::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	FReply Reply = SPtRow::OnMouseButtonDown(MyGeometry, MouseEvent);
	bDragging = bPressed && IsOnTrack(MouseEvent.GetScreenSpacePosition());
	if (bDragging)
	{
		SetFromScreen(MouseEvent.GetScreenSpacePosition());
	}
	return Reply;
}

FReply SPtSlider::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	bDragging = false;
	return SPtRow::OnMouseButtonUp(MyGeometry, MouseEvent);
}

FReply SPtSlider::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bDragging && bPressed && IsActive())
	{
		SetFromScreen(MouseEvent.GetScreenSpacePosition());
		return FReply::Handled();
	}
	return SPtRow::OnMouseMove(MyGeometry, MouseEvent);
}

// ------------------------------------------------------------------------------------
// SPtMenuRoot

void SPtMenuRoot::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SAssignNew(Backdrop, SBorder)
		.BorderImage(PtMenuStyle::FillBrush(FLinearColor::White))
		.BorderBackgroundColor_Lambda([this]() { return FSlateColor(PtMenuStyle::Rgb(0x0f1319, AlphaValue)); })
		.Padding(FMargin(0.0f))
		[
			SAssignNew(Holder, SBox)
		]
	];
}

void SPtMenuRoot::SetPage(TSharedRef<SWidget> Content, float BackdropAlpha, bool bCentred)
{
	AlphaValue = BackdropAlpha;
	Holder->SetContent(
		SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(bCentred ? VAlign_Center : VAlign_Top)
		.Padding(FMargin(0.0f, bCentred ? 0.0f : 28.0f, 0.0f, 20.0f))
		[
			Content
		]);
}

void SPtMenuRoot::ResetFocusList()
{
	Focusables.Reset();
	Shortcuts.Reset();
	OnEscape = nullptr;
	Scroll.Reset();
}

void SPtMenuRoot::AddFocusable(TSharedRef<SWidget> Widget)
{
	Focusables.Add(Widget);
}

void SPtMenuRoot::AddShortcut(const FKey& Key, TFunction<void()> Handler)
{
	Shortcuts.Add(Key, MoveTemp(Handler));
}

int32 SPtMenuRoot::GetFocusedIndex() const
{
	for (int32 Index = 0; Index < Focusables.Num(); ++Index)
	{
		const TSharedPtr<SWidget> Widget = Focusables[Index].Pin();
		if (Widget.IsValid() && (Widget->HasKeyboardFocus() || Widget->HasFocusedDescendants()))
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

TSharedPtr<SWidget> SPtMenuRoot::GetFocusable(int32 Index) const
{
	return Focusables.IsValidIndex(Index) ? Focusables[Index].Pin() : TSharedPtr<SWidget>();
}

bool SPtMenuRoot::FocusWidget(const TSharedRef<SWidget>& Widget)
{
	if (!FSlateApplication::IsInitialized())
	{
		return false;
	}
	if (const TSharedPtr<SScrollBox> ScrollBox = Scroll.Pin())
	{
		ScrollBox->ScrollDescendantIntoView(Widget, true, EDescendantScrollDestination::IntoView, 24.0f);
	}
	return FSlateApplication::Get().SetKeyboardFocus(Widget, EFocusCause::Navigation);
}

bool SPtMenuRoot::FocusIndex(int32 Index)
{
	const TSharedPtr<SWidget> Widget = GetFocusable(Index);
	return Widget.IsValid() && FocusWidget(Widget.ToSharedRef());
}

bool SPtMenuRoot::FocusFirst()
{
	for (int32 Index = 0; Index < Focusables.Num(); ++Index)
	{
		const TSharedPtr<SWidget> Widget = Focusables[Index].Pin();
		if (Widget.IsValid() && Widget->IsEnabled())
		{
			return FocusIndex(Index);
		}
	}
	return false;
}

bool SPtMenuRoot::MoveFocus(int32 Delta)
{
	const int32 Count = Focusables.Num();
	if (Count == 0)
	{
		return false;
	}
	int32 Index = GetFocusedIndex();
	for (int32 Tries = 0; Tries < Count; ++Tries)
	{
		Index = (Index == INDEX_NONE) ? (Delta > 0 ? 0 : Count - 1) : ((Index + Delta) % Count + Count) % Count;
		const TSharedPtr<SWidget> Widget = Focusables[Index].Pin();
		if (Widget.IsValid() && Widget->IsEnabled())
		{
			return FocusIndex(Index);
		}
	}
	return false;
}

FText SPtMenuRoot::GetHighlightedDescription() const
{
	const SPtRow* Focused = nullptr;
	for (const TWeakPtr<SWidget>& Weak : Focusables)
	{
		const TSharedPtr<SWidget> Widget = Weak.Pin();
		if (!Widget.IsValid() || Widget->GetType() == FName(TEXT("SEditableTextBox")))
		{
			continue;
		}
		const SPtRow* Row = static_cast<const SPtRow*>(Widget.Get());
		if (Row->IsHovered() && Row->IsEnabled())
		{
			return Row->GetDescription();
		}
		if (Row->HasKeyboardFocus())
		{
			Focused = Row;
		}
	}
	return Focused != nullptr ? Focused->GetDescription() : FText::GetEmpty();
}

bool SPtMenuRoot::TextFieldHasFocus() const
{
	if (!FSlateApplication::IsInitialized())
	{
		return false;
	}
	const TSharedPtr<SWidget> Widget = FSlateApplication::Get().GetUserFocusedWidget(0);
	return Widget.IsValid() && Widget->GetType() == FName(TEXT("SEditableText"));
}

FReply SPtMenuRoot::OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_LeftStick_Up)
	{
		return MoveFocus(-1) ? FReply::Handled() : FReply::Unhandled();
	}
	if (Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down || Key == EKeys::Gamepad_LeftStick_Down)
	{
		return MoveFocus(+1) ? FReply::Handled() : FReply::Unhandled();
	}
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
	{
		if (OnEscape)
		{
			OnEscape();
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}
	if (!TextFieldHasFocus())
	{
		if (const TFunction<void()>* Shortcut = Shortcuts.Find(Key))
		{
			(*Shortcut)();
			return FReply::Handled();
		}
	}
	return FReply::Unhandled();
}

FReply SPtMenuRoot::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	// The root has the focus after a click on the backdrop: the first key brings it back to a row.
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Left || Key == EKeys::Right)
	{
		return FocusFirst() ? FReply::Handled() : FReply::Unhandled();
	}
	return FReply::Unhandled();
}
