// Owner: C7 (menus and settings). B1 wrote the first version; the public API below that B1
// declared (Get, Gameplay, Graphics, Hud, MakeNewGame, ApplyPoolToolSettings) is frozen for
// wave C (C3, C6, C9 read it). C7 added the members after it.
//
// Saved in GameUserSettings.ini (Config/DefaultEngine.ini names this class as
// GameUserSettingsClassName).
//
// Mapping of pooltool's graphics settings (ue/mockups/settings.html) onto Unreal:
//   Quality              Unreal's overall scalability level 0..4 (sg.* groups)
//   Frame rate           the engine's frame rate limit (t.MaxFPS); 0 is unlimited, 1..4 become 5
//   Inactive frame rate  t.MaxFPS while the window is not active
//   Environment shadows  scalability group sg.ShadowQuality 0 when off
//   Advanced shader      off: sg.ShadingQuality 0 (the simplest material level)
//   Physically based     on: sg.ShadingQuality at least 2 (high material quality)
//   Lighting             off: the viewport's lighting show flag (flat shading)
//   Room, Floor, Table   actors tagged PtRoom, PtFloor and the table actor are hidden
//   HUD elements         FPtHudElements (C6 obeys)

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTypes.h"
#include "GameFramework/GameUserSettings.h"

#include "PtUserSettings.generated.h"

class UPtTableSubsystem;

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

	// -- Added by C7 ------------------------------------------------------------------

	/** Render the floor of the level (actors tagged PtFloor). */
	UPROPERTY(Config)
	bool bFloor = true;

	/** Render the table (the table actor of UPtTableSubsystem). */
	UPROPERTY(Config)
	bool bTable = true;

	/** Full materials (off: the simplest material level). */
	UPROPERTY(Config)
	bool bAdvancedShader = true;

	/** Scene lighting (off: flat shading). */
	UPROPERTY(Config)
	bool bLighting = true;

	/** Physically based materials: picks the high material quality level. */
	UPROPERTY(Config)
	bool bPhysicallyBased = true;

	/**
	 * Cloth of the carom tables: one of C3's cloths (UPtTableSubsystem::GetCaromCloths:
	 * blue, green, grey); empty: the style's own cloth. Wave D replaced C7's own colour
	 * (written into the geometry), which C3's styled table does not read.
	 */
	UPROPERTY(Config)
	FString CaromCloth;

	/** Clamp every value to what the menu offers and the engine accepts. */
	void Sanitize();

	/** Graphics, scene and HUD settings back to their defaults (gameplay settings stay). */
	void ResetPoolToolDefaults();

	/** Apply quality, shadows, shading, frame rates and vsync to the engine (no saving). */
	void ApplyGraphicsToEngine();

	/** The Hud flags as one: true when any HUD element is shown. */
	bool IsAnyHudElementShown() const;

	/** Set every HUD element at once (the "HUD elements" switch). */
	void SetAllHudElements(bool bShown);

	/** The carom style to give UPtTableSubsystem::SetCaromStyle (None: the table's default). */
	FName GetCaromStyleName() const;

	/** The carom cloth to give UPtTableSubsystem::SetCaromCloth (None: the style's own). */
	FName GetCaromClothName() const;

	/**
	 * Give the table subsystem the saved carom style and cloth (C9 calls it before
	 * SpawnTable; the settings page calls it on a change, and C3 rebuilds a shown table).
	 * An unknown style falls back to the first (default) style, an unknown cloth to the
	 * style's own.
	 */
	void ApplyCaromLook(UPtTableSubsystem& Tables) const;

	/** Frame rate limit as the engine takes it: 0 unlimited, otherwise 5 to 1000. */
	static int32 ClampFrameRate(int32 Fps);

	/** sg.ShadowQuality for these settings (0 when shadows are off, else the overall level, at most 3). */
	int32 GetShadowQualityLevel() const;

	/** sg.ShadingQuality for these settings (0 without the advanced shader, at least 2 when physically based). */
	int32 GetShadingQualityLevel() const;

	/** The frame rate limit that applies now: Graphics.MaxFps when active, Graphics.InactiveFps otherwise. */
	int32 GetEffectiveFps(bool bWindowActive) const;

	// UGameUserSettings
	virtual void ApplyNonResolutionSettings() override;
	virtual void SetToDefaults() override;
	virtual void BeginDestroy() override;

private:
	void BindActivation();
	void OnActivationChanged(bool bActive);

	bool bWindowActive = true;
	bool bActivationBound = false;
	FDelegateHandle ActivationHandle;
};
