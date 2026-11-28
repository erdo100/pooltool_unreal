// Owner: C7 (menus and settings). The UMG widget that holds the menu pages. It is a
// UUserWidget (so it joins the viewport, focus and input the way every widget does) whose
// content is built in C++ from the Slate rows of SPtMenuWidgets.h: no widget asset.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Menu/PtMenuSubsystem.h"

#include "PtMenuWidget.generated.h"

class SPtMenuRoot;
class SEditableTextBox;

UCLASS()
class UPtMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void Init(UPtMenuSubsystem* InOwner);

	/** Build the page and give its first row the keyboard focus. */
	void ShowPage(EPtMenuPage Page);

	/** Build the current page again (the offers changed), keeping the focused row. Deferred to the next tick. */
	void RequestRefresh();

	/** Give the row at this index of the focus list the keyboard focus (and scroll it into view). */
	void FocusRow(int32 Index);

	EPtMenuPage GetPage() const { return Page; }

	/** For tests: the root and its rows. */
	TSharedPtr<SPtMenuRoot> GetRoot() const { return Root; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void Build();
	TSharedRef<SWidget> BuildMain();
	TSharedRef<SWidget> BuildPause();
	TSharedRef<SWidget> BuildSetup();
	TSharedRef<SWidget> BuildSettings();

	TWeakObjectPtr<UPtMenuSubsystem> Owner;
	TSharedPtr<SPtMenuRoot> Root;
	EPtMenuPage Page = EPtMenuPage::None;
	bool bWantFocus = false;
	bool bRefreshPending = false;
	int32 RefocusIndex = INDEX_NONE;
};
