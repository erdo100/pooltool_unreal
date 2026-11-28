// Owner: C6 (HUD). The public members up to "Additions" were declared by B1 and are frozen for
// wave C (C8, C9, C11, C13, C14 feed them). The HUD is a UMG widget built in C++ (no
// Blueprints, no widget assets) after ue/mockups/hud.html: english (a, b), jack (theta),
// power (V0), player stats, help, log, ball in hand, message, logo and frame rate.
//
// Every call only stores data; the widget is created on the first call that needs it (a game
// world with a player controller or game instance), so worlds without a viewport, such as the
// tests, hold the model and nothing else. Texts may mark key caps with backticks.
//
// Demo: -PtDemo=HUD shows sample values (add -PtDemoHelp for the help overlay and
// -PtDemoOver for the game-over message), then logs "[HUD] demo ready".

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTypes.h"
#include "HUD/PtHudModel.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtHudSubsystem.generated.h"

class UPtHudWidget;

UCLASS()
class POOLTOOLUE_API UPtHudSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UPtHudSubsystem();

	/** Show or hide the whole HUD (menus hide it). */
	void SetHudVisible(bool bVisible);
	bool IsHudVisible() const;

	/** Which elements are shown (settings, C7). */
	void SetElements(const FPtHudElements& Elements);

	/** English (a, b), jack (theta) and power (V0). */
	void SetStroke(const FPtStroke& Stroke);

	/** Player stats, scores, inning, active player. */
	void SetState(const FPtState& State);

	/** Lines for the log window (state.log, link errors). */
	void AddLogLines(const TArray<FString>& Lines);

	void SetHelpVisible(bool bVisible);

	/** The ball-in-hand hint. */
	void SetBallInHandHint(bool bVisible);

	/** A centred message ("Game over: Ann wins"); empty hides it. */
	void SetMessage(const FString& Message);

	// ---- Additions (C6) ----

	/** What the HUD shows now; the tests and the demo read it. */
	const FPtHudModel& GetModel() const { return *Model; }

	bool IsHelpVisible() const { return Model->bHelp; }

	/** The widget, or null while none exists (no viewport, or HUD never shown). */
	UUserWidget* GetWidget() const;

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	/** Called after every change: creates the widget when needed, refreshes it. */
	void Changed();
	void EnsureWidget();

	TSharedRef<FPtHudModel> Model;

	UPROPERTY(Transient)
	TObjectPtr<UPtHudWidget> Widget;
};
