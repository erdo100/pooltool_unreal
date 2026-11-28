// Owner: C7 (menus and settings). The Slate widgets the menu pages are made of, after
// ue/mockups: a button, a choice (left and right change the value), a toggle, a text row, and
// the root that moves focus with up and down and handles Escape and shortcut keys.
//
// Every row is one focusable widget: keyboard focus (blue outline and stripe) and mouse
// hover (lighter fill) are different looks, and nothing is told by colour alone: a toggle
// says On or Off, a choice shows its value between < and >.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;
class SBox;
class STextBlock;

namespace PtMenuStyle
{
	/** An sRGB colour 0xRRGGBB as the linear colour Slate wants. */
	FLinearColor Rgb(uint32 Rgb, float Alpha = 1.0f);

	FLinearColor Text();
	FLinearColor Dim();
	FLinearColor Blue();
	FLinearColor Orange();
	FLinearColor Panel();

	/** Body text, about 13 px at 1080p; the menus have little size hierarchy. */
	FSlateFontInfo Body();
	FSlateFontInfo Bold();

	const FSlateBrush* PanelBrush();
	const FSlateBrush* RowBrush(bool bFocused, bool bHovered);
	const FSlateBrush* FillBrush(const FLinearColor& Colour);
	const FSlateBrush* CheckOnBrush();
	const FSlateBrush* CheckOffBrush();
}

/** A focusable row of a menu page: the base of the button, choice and toggle. */
class SPtRow : public SCompoundWidget
{
public:
	/** What this row does, shown under the main menu and as a line on the other pages. */
	const FText& GetDescription() const { return Description; }

	/** The row's name ("Room", "Frame Rate"). */
	const FText& GetLabel() const { return Label; }

	/** Hovered or focused: the row the description line talks about. */
	bool IsHighlighted() const { return IsHovered() || HasKeyboardFocus(); }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	/** Enter, Space or a click. */
	virtual void Activate() {}

	/** Left (-1) or right (+1); true when the row used the key. */
	virtual bool Step(int32 /*Delta*/) { return false; }

	/** A click at this screen position; the default activates. */
	virtual void Click(const FVector2D& /*ScreenPosition*/) { Activate(); }

protected:
	/** Build the row: a bordered, focus-aware frame around Inner. */
	void InitRow(TSharedRef<SWidget> Inner, const TAttribute<bool>& Enabled, const FText& InDescription, float MinHeight);

	FSlateColor TextColour() const;

	FText Label;
	FText Description;
	bool bPressed = false;
};

class SPtButton : public SPtRow
{
public:
	SLATE_BEGIN_ARGS(SPtButton) : _Bold(false) {}
		SLATE_ARGUMENT(FText, Label)
		SLATE_ARGUMENT(FText, Subtitle)
		SLATE_ARGUMENT(FText, Description)
		SLATE_ARGUMENT(bool, Bold)
		SLATE_ATTRIBUTE(bool, Enabled)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Activate() override;

private:
	FSimpleDelegate OnClicked;
};

class SPtChoice : public SPtRow
{
public:
	SLATE_BEGIN_ARGS(SPtChoice) : _LabelWidth(210.0f) {}
		SLATE_ARGUMENT(FText, Label)
		SLATE_ARGUMENT(FText, Description)
		SLATE_ARGUMENT(TArray<FText>, Options)
		SLATE_ATTRIBUTE(int32, Selected)
		SLATE_ARGUMENT(float, LabelWidth)
		SLATE_ATTRIBUTE(bool, Enabled)
		SLATE_EVENT(TDelegate<void(int32)>, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Activate() override { Step(+1); }
	virtual bool Step(int32 Delta) override;
	virtual void Click(const FVector2D& ScreenPosition) override;

	int32 GetSelected() const { return Selected.Get(); }
	const TArray<FText>& GetOptions() const { return Options; }

private:
	FText GetValueText() const;

	TArray<FText> Options;
	TAttribute<int32> Selected;
	TDelegate<void(int32)> OnChanged;
	TSharedPtr<SWidget> ValueArea;
};

class SPtToggle : public SPtRow
{
public:
	SLATE_BEGIN_ARGS(SPtToggle) : _LabelWidth(210.0f) {}
		SLATE_ARGUMENT(FText, Label)
		SLATE_ARGUMENT(FText, Description)
		SLATE_ATTRIBUTE(bool, IsChecked)
		SLATE_ARGUMENT(float, LabelWidth)
		SLATE_ATTRIBUTE(bool, Enabled)
		SLATE_EVENT(TDelegate<void(bool)>, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Activate() override;
	virtual bool Step(int32 Delta) override;

	bool IsOn() const { return Checked.Get(); }

private:
	TAttribute<bool> Checked;
	TDelegate<void(bool)> OnChanged;
};

/**
 * Added in wave D (D-merge, for D3's master volume): a value from 0 to 1. Left and right
 * change it by StepSize, a click or a drag on the bar sets it; the value is written as a
 * percentage beside the bar, so the bar's fill is never the only cue.
 */
class SPtSlider : public SPtRow
{
public:
	SLATE_BEGIN_ARGS(SPtSlider) : _LabelWidth(210.0f), _StepSize(0.05f) {}
		SLATE_ARGUMENT(FText, Label)
		SLATE_ARGUMENT(FText, Description)
		SLATE_ATTRIBUTE(float, Value)
		SLATE_ARGUMENT(float, LabelWidth)
		SLATE_ARGUMENT(float, StepSize)
		SLATE_ATTRIBUTE(bool, Enabled)
		SLATE_EVENT(TDelegate<void(float)>, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool Step(int32 Delta) override;
	virtual void Click(const FVector2D& ScreenPosition) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	float GetValue() const { return FMath::Clamp(Value.Get(), 0.0f, 1.0f); }

	/**
	 * Whether the row takes changes: its Enabled attribute read now. The widget's own enabled
	 * state is a cached copy that Slate refreshes only when it paints, which headless tests
	 * never do.
	 */
	bool IsActive() const { return EnabledWhen.IsSet() ? EnabledWhen.Get() : IsEnabled(); }

private:
	/** Whether a screen position lies on the bar (a few pixels of slack at its ends). */
	bool IsOnTrack(const FVector2D& ScreenPosition) const;
	/** Set the value from a position on the bar, rounded to whole percent. */
	void SetFromScreen(const FVector2D& ScreenPosition);
	void Change(float NewValue);

	TAttribute<float> Value;
	TAttribute<bool> EnabledWhen;
	float StepSize = 0.05f;
	bool bDragging = false;
	TDelegate<void(float)> OnChanged;
	TSharedPtr<SWidget> Track;
};

/**
 * The root of a menu page: a backdrop, the page content, key handling for the whole page
 * (up and down move the focus through the registered rows, Escape, shortcut keys) and the
 * description line.
 */
class SPtMenuRoot : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPtMenuRoot) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	/** Replace the page: its content, backdrop opacity, whether it sits at the top or in the middle. */
	void SetPage(TSharedRef<SWidget> Content, float BackdropAlpha, bool bCentred);

	/** Forget the rows of the last page (before building the next). */
	void ResetFocusList();

	/** Rows in focus order (up and down). A text box is registered the same way. */
	void AddFocusable(TSharedRef<SWidget> Widget);

	/** The scroll box that holds the rows, if any: focus scrolls the row into view. */
	void SetScrollBox(TSharedPtr<SScrollBox> InScroll) { Scroll = InScroll; }

	/** Escape (and the gamepad's B button). */
	void SetOnEscape(TFunction<void()> Handler) { OnEscape = MoveTemp(Handler); }

	/** A key outside text fields (the main menu's n). */
	void AddShortcut(const FKey& Key, TFunction<void()> Handler);

	/** The first enabled row gets keyboard focus; false while the widget is not yet in a window. */
	bool FocusFirst();

	/** Give this widget keyboard focus and scroll it into view. */
	bool FocusWidget(const TSharedRef<SWidget>& Widget);

	/** Move focus by Delta rows (wraps); false when nothing could take it. */
	bool MoveFocus(int32 Delta);

	/** The description of the hovered row, else of the focused row, else empty. */
	FText GetHighlightedDescription() const;

	int32 NumFocusables() const { return Focusables.Num(); }
	/** Index of the focused row in the focus list, or INDEX_NONE. */
	int32 GetFocusedIndex() const;
	/** The row (or text box) at an index of the focus list. */
	TSharedPtr<SWidget> GetFocusable(int32 Index) const;

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
	bool TextFieldHasFocus() const;
	bool FocusIndex(int32 Index);

	TSharedPtr<SBox> Holder;
	TSharedPtr<SWidget> Backdrop;
	float AlphaValue = 0.88f;
	TArray<TWeakPtr<SWidget>> Focusables;
	TWeakPtr<SScrollBox> Scroll;
	TFunction<void()> OnEscape;
	TMap<FKey, TFunction<void()>> Shortcuts;
};
