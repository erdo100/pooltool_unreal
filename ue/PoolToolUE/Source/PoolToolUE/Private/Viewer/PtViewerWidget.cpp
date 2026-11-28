// Owner: C13 (viewer mode). See PtViewerWidget.h.

#include "Viewer/PtViewerWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Viewer/PtViewerSubsystem.h"

namespace PtViewerLook
{
	// Flat and quiet: one text size (about 13 px at 1080p), meaning in words and shapes.
	constexpr int32 FontSize = 10;
	const FLinearColor Panel(0.04f, 0.06f, 0.09f, 0.82f);
	const FLinearColor Text(0.90f, 0.92f, 0.95f);
	const FLinearColor Dim(0.62f, 0.67f, 0.74f);
	const FLinearColor CurrentRow(0.10f, 0.32f, 0.66f, 0.95f);
	const FLinearColor Warn(1.0f, 0.62f, 0.15f);
	const FLinearColor Fill(0.25f, 0.55f, 0.95f);
	const FLinearColor Other(0.0f, 0.0f, 0.0f, 0.0f);
	constexpr int32 MaxRows = 12;

	UTextBlock* MakeText(UWidgetTree* Tree, const FString& Text_, const FLinearColor& Color, bool bBold)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Block->SetText(FText::FromString(Text_));
		FSlateFontInfo Font = Block->GetFont();
		Font.Size = FontSize;
		if (bBold)
		{
			Font.TypefaceFontName = FName(TEXT("Bold"));
		}
		Block->SetFont(Font);
		Block->SetColorAndOpacity(FSlateColor(Color));
		return Block;
	}
}

void UPtViewerWidget::SetViewer(UPtViewerSubsystem* InViewer)
{
	Viewer = InViewer;
	Refresh();
}

TSharedRef<SWidget> UPtViewerWidget::RebuildWidget()
{
	if (WidgetTree != nullptr && WidgetTree->RootWidget == nullptr)
	{
		UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Canvas"));
		WidgetTree->RootWidget = Canvas;

		// Top left: title, mode and the list.
		UBorder* Left = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("LeftPanel"));
		Left->SetBrushColor(PtViewerLook::Panel);
		Left->SetPadding(FMargin(14.0f, 10.0f));
		UCanvasPanelSlot* LeftSlot = Canvas->AddChildToCanvas(Left);
		LeftSlot->SetAutoSize(true);
		LeftSlot->SetPosition(FVector2D(24.0, 24.0));

		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LeftColumn"));
		Left->SetContent(Column);

		TitleText = PtViewerLook::MakeText(WidgetTree, FString(), PtViewerLook::Text, true);
		Column->AddChildToVerticalBox(TitleText);
		ModeText = PtViewerLook::MakeText(WidgetTree, FString(), PtViewerLook::Dim, false);
		UVerticalBoxSlot* ModeSlot = Column->AddChildToVerticalBox(ModeText);
		ModeSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 8.0f));
		List = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("List"));
		Column->AddChildToVerticalBox(List);

		// Bottom centre: time, progress and the keys.
		UBorder* Bottom = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BottomPanel"));
		Bottom->SetBrushColor(PtViewerLook::Panel);
		Bottom->SetPadding(FMargin(14.0f, 10.0f));
		UCanvasPanelSlot* BottomSlot = Canvas->AddChildToCanvas(Bottom);
		BottomSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
		BottomSlot->SetAlignment(FVector2D(0.5, 1.0));
		BottomSlot->SetAutoSize(false);
		BottomSlot->SetSize(FVector2D(640.0, 82.0));
		BottomSlot->SetPosition(FVector2D(0.0, -24.0));

		UVerticalBox* Row = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("BottomColumn"));
		Bottom->SetContent(Row);
		StatusText = PtViewerLook::MakeText(WidgetTree, FString(), PtViewerLook::Text, false);
		Row->AddChildToVerticalBox(StatusText);
		Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("Bar"));
		Bar->SetFillColorAndOpacity(PtViewerLook::Fill);
		Bar->SetPercent(0.0f);
		UVerticalBoxSlot* BarSlot = Row->AddChildToVerticalBox(Bar);
		BarSlot->SetPadding(FMargin(0.0f, 6.0f));
		Row->AddChildToVerticalBox(PtViewerLook::MakeText(WidgetTree,
			TEXT("Next / previous shot    Pause    Rewind    Faster / slower    Esc closes the viewer"),
			PtViewerLook::Dim, false));
	}
	TSharedRef<SWidget> Result = Super::RebuildWidget();
	Refresh();
	return Result;
}

void UPtViewerWidget::Refresh()
{
	ListLines.Reset();
	if (Viewer == nullptr)
	{
		return;
	}
	const int32 Num = Viewer->GetNumShots();
	const int32 Current = Viewer->GetCurrentShot();
	const int32 First = FMath::Clamp(Current - PtViewerLook::MaxRows / 2, 0, FMath::Max(0, Num - PtViewerLook::MaxRows));
	const int32 Last = FMath::Min(Num, First + PtViewerLook::MaxRows);
	for (int32 Index = First; Index < Last; ++Index)
	{
		ListLines.Add(FString::Printf(TEXT("%s %s"), !Viewer->IsParallel() && Index == Current ? TEXT(">") : TEXT(" "), *Viewer->GetShotLabel(Index)));
	}

	if (TitleText == nullptr || List == nullptr || WidgetTree == nullptr)
	{
		return;
	}
	TitleText->SetText(FText::FromString(Viewer->GetTitle().IsEmpty() ? TEXT("Shots") : Viewer->GetTitle()));
	ModeText->SetText(FText::FromString(Viewer->IsParallel()
		? FString::Printf(TEXT("Parallel: all %d shots at once"), Num)
		: FString::Printf(TEXT("One shot at a time, %d shots"), Num)));

	List->ClearChildren();
	if (First > 0)
	{
		List->AddChildToVerticalBox(PtViewerLook::MakeText(WidgetTree, FString::Printf(TEXT("  ... %d more above"), First), PtViewerLook::Dim, false));
	}
	for (int32 Index = First; Index < Last; ++Index)
	{
		const bool bCurrent = !Viewer->IsParallel() && Index == Current;
		UBorder* RowBox = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		RowBox->SetBrushColor(bCurrent ? PtViewerLook::CurrentRow : PtViewerLook::Other);
		RowBox->SetPadding(FMargin(6.0f, 2.0f));
		RowBox->SetContent(PtViewerLook::MakeText(WidgetTree, ListLines[Index - First], PtViewerLook::Text, bCurrent));
		List->AddChildToVerticalBox(RowBox);
	}
	if (Last < Num)
	{
		List->AddChildToVerticalBox(PtViewerLook::MakeText(WidgetTree, FString::Printf(TEXT("  ... %d more below"), Num - Last), PtViewerLook::Dim, false));
	}
	UpdateTime();
}

void UPtViewerWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UpdateTime();
}

void UPtViewerWidget::UpdateTime()
{
	UWorld* World = GetWorld();
	UPtPlaybackSubsystem* Playback = World != nullptr ? World->GetSubsystem<UPtPlaybackSubsystem>() : nullptr;
	if (Viewer == nullptr || Playback == nullptr)
	{
		return;
	}
	const double Time = Playback->GetTime();
	const double End = Playback->GetEndTime();
	const bool bPaused = Playback->IsPaused();
	const bool bFinished = Playback->HasShot() && !Playback->IsPlaying() && !bPaused;
	FString State;
	if (bPaused)
	{
		State = TEXT("   PAUSED");
	}
	else if (bFinished)
	{
		State = TEXT("   FINISHED");
	}
	StatusLine = Viewer->IsParallel()
		? FString::Printf(TEXT("All %d shots   t %.2f / %.2f s   speed %.3gx%s"), Viewer->GetNumShots(), Time, End, Playback->GetSpeed(), *State)
		: FString::Printf(TEXT("Shot %d / %d   t %.2f / %.2f s   speed %.3gx%s"), Viewer->GetCurrentShot() + 1, Viewer->GetNumShots(),
			Time, End, Playback->GetSpeed(), *State);
	if (StatusText != nullptr)
	{
		StatusText->SetText(FText::FromString(StatusLine));
		StatusText->SetColorAndOpacity(FSlateColor(bPaused || bFinished ? PtViewerLook::Warn : PtViewerLook::Text));
	}
	if (Bar != nullptr)
	{
		Bar->SetPercent(End > 0.0 ? static_cast<float>(FMath::Clamp(Time / End, 0.0, 1.0)) : 0.0f);
	}
}
