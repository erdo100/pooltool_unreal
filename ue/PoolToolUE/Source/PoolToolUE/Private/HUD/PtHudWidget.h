// Owner: C6 (HUD). The HUD widget: a UUserWidget whose content is built in C++ (no widget
// asset), after ue/mockups/hud.html. It only draws an FPtHudModel; UPtHudSubsystem owns both.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HUD/PtHudModel.h"

#include "PtHudWidget.generated.h"

class SBorder;
class SBox;
class STextBlock;
class SVerticalBox;

UCLASS()
class UPtHudWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Call once, before the widget is added to the viewport. */
	void Init(TSharedRef<FPtHudModel> InModel);

	/** Rebuild the parts whose data changed (players, log, message, ball-in-hand text). */
	void Refresh();

	/** Frames per second shown in the corner (smoothed). */
	float GetShownFps() const { return Fps; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void RebuildPlayers();
	void RebuildLog();
	void RebuildMessage();
	void RebuildBallInHandText();

	TSharedPtr<FPtHudModel> Model;

	TSharedPtr<SVerticalBox> PlayersBox;
	TSharedPtr<SVerticalBox> LogBox;
	TSharedPtr<SBox> MessageBox;
	TSharedPtr<SBox> BallInHandTextBox;
	TSharedPtr<SWidget> BallInHandPanel;
	TSharedPtr<STextBlock> FpsText;

	/** One entry per line shown in LogBox, for the fade-in. */
	TArray<TSharedPtr<SWidget>> LogLineWidgets;
	TArray<double> LogLineAdded;

	int32 BuiltPlayersRevision = -1;
	int32 BuiltLogRevision = -1;
	FString BuiltMessage;
	bool bBuiltMessage = false;

	float Fps = 0.0f;
};
