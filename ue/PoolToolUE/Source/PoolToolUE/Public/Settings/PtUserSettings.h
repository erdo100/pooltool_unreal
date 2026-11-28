// Owner: C7 (menus and settings). B1 wrote this stub; the public API below is frozen for
// wave C (C3, C6, C9 read it). C7 adds what pooltool's settings menu has and maps the
// graphics settings onto Unreal (scalability, frame rate, shadows).
//
// Saved in GameUserSettings.ini (Config/DefaultEngine.ini names this class as
// GameUserSettingsClassName).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTypes.h"
#include "GameFramework/GameUserSettings.h"

#include "PtUserSettings.generated.h"

UCLASS(Config = GameUserSettings, ConfigDoNotCheckDefaults)
class POOLTOOLUE_API UPtUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	/** The settings object (GEngine's game user settings). */
	static UPtUserSettings* Get();

	UPROPERTY(Config)
	FPtGameplaySettings Gameplay;

	UPROPERTY(Config)
	FPtGraphicsSettings Graphics;

	UPROPERTY(Config)
	FPtHudElements Hud;

	/** The new_game request these gameplay settings make. */
	FPtNewGame MakeNewGame() const;

	/** Apply graphics settings to the engine and save everything. */
	void ApplyPoolToolSettings();
};
