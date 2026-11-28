// Owner: C6 (HUD). B1 wrote this stub; the public API below is frozen for wave C (C8, C9,
// C11, C13, C14 feed it). C6 builds the widgets in C++ (UMG, no Blueprints) after
// ue/mockups/hud.html: english, jack, power, player stats, help, log, ball in hand, logo.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTypes.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtHudSubsystem.generated.h"

UCLASS()
class POOLTOOLUE_API UPtHudSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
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

private:
	bool bVisible = true;
};
