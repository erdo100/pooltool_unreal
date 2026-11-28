// Mock (shared, owner: the integrator). See PtMockDemo.h.

#include "Mock/PtMockDemo.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Core/PtLog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"

TSharedRef<SWidget> UPtCoreDemoWidget::RebuildWidget()
{
	if (WidgetTree != nullptr && WidgetTree->RootWidget == nullptr)
	{
		UCanvasPanel* Canvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Canvas"));
		WidgetTree->RootWidget = Canvas;

		UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Panel"));
		Panel->SetBrushColor(FLinearColor(0.02f, 0.05f, 0.04f, 0.85f));
		Panel->SetPadding(FMargin(24.0f, 18.0f));
		UCanvasPanelSlot* PanelSlot = Canvas->AddChildToCanvas(Panel);
		PanelSlot->SetAutoSize(true);
		PanelSlot->SetPosition(FVector2D(48.0, 48.0));

		UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Column"));
		Panel->SetContent(Column);

		UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Title"));
		Title->SetText(FText::FromString(TEXT("pooltool on Unreal")));
		FSlateFontInfo TitleFont = Title->GetFont();
		TitleFont.Size = 32;
		Title->SetFont(TitleFont);
		Title->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.93f, 0.85f)));
		Column->AddChildToVerticalBox(Title);

		UTextBlock* Line = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Line"));
		Line->SetText(FText::FromString(TEXT("UMG check: this panel is a widget built in C++ (-PtDemo=Core)")));
		Line->SetColorAndOpacity(FSlateColor(FLinearColor(0.75f, 0.85f, 0.8f)));
		Column->AddChildToVerticalBox(Line);

		UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("Bar"));
		Bar->SetPercent(0.62f);
		Bar->SetFillColorAndOpacity(FLinearColor(0.85f, 0.55f, 0.15f));
		Column->AddChildToVerticalBox(Bar);
	}
	return Super::RebuildWidget();
}

void UPtCoreDemoSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FString Demo;
	if (!InWorld.IsGameWorld() || !FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) || Demo != TEXT("Core"))
	{
		return;
	}
	UPtCoreDemoWidget* Widget = nullptr;
	if (APlayerController* Controller = InWorld.GetFirstPlayerController())
	{
		Widget = CreateWidget<UPtCoreDemoWidget>(Controller, UPtCoreDemoWidget::StaticClass());
	}
	else if (UGameInstance* GameInstance = InWorld.GetGameInstance())
	{
		Widget = CreateWidget<UPtCoreDemoWidget>(GameInstance, UPtCoreDemoWidget::StaticClass());
	}
	if (Widget == nullptr)
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Core] demo: no player controller or game instance for the widget"));
		return;
	}
	Widget->AddToViewport();
	UE_LOG(LogPoolTool, Log, TEXT("[Core] demo ready"));
}
