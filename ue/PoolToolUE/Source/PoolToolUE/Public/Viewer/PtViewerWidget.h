// Owner: C13 (viewer mode). The viewer's own UMG panel, built in C++ (no widget assets):
// the title, the list of shots with the current one marked, the mode (one shot or
// parallel), a progress bar with the time, and the key hints. Created by
// UPtViewerSubsystem when a player controller exists.
//
// The current shot is marked twice (a filled blue bar and a ">" in front of the line),
// the paused state by the word PAUSED in orange, never by colour alone.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"

#include "PtViewerWidget.generated.h"

class UBorder;
class UProgressBar;
class UTextBlock;
class UVerticalBox;
class UPtViewerSubsystem;

UCLASS()
class POOLTOOLUE_API UPtViewerWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Show this subsystem's title and list; call again when they change. */
	void SetViewer(UPtViewerSubsystem* InViewer);

	/** Rebuild the title, the list and the mode line. */
	void Refresh();

	/** The lines the list shows now (for tests and logs). */
	TArray<FString> GetListLines() const { return ListLines; }

	/** "Shot 2 / 5 ...": the status line. */
	FString GetStatusLine() const { return StatusLine; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void UpdateTime();

	UPROPERTY()
	TObjectPtr<UPtViewerSubsystem> Viewer;

	UPROPERTY()
	TObjectPtr<UTextBlock> TitleText;
	UPROPERTY()
	TObjectPtr<UTextBlock> ModeText;
	UPROPERTY()
	TObjectPtr<UVerticalBox> List;
	UPROPERTY()
	TObjectPtr<UTextBlock> StatusText;
	UPROPERTY()
	TObjectPtr<UProgressBar> Bar;

	TArray<FString> ListLines;
	FString StatusLine;
};
