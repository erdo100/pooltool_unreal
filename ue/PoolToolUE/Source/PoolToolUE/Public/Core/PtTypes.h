// Core (shared, owner: the integrator). Small value types that several wave C packages
// pass between each other. Frozen for wave C: a package that needs a change asks the
// integrator (needs_from_others) instead of editing this file.
//
// Units: everything named ...Degrees is in degrees, V0 in m/s (pooltool's units, as in
// the shoot message); world positions are Unreal centimetres (see PtUnits.h).

#pragma once

#include "CoreMinimal.h"

#include "PtTypes.generated.h"

/** The game phase (C9 drives it; C5, C6, C8, C11, C12 follow it). */
UENUM()
enum class EPtGamePhase : uint8
{
	/** Nothing running (startup, editor). */
	None,
	/** The main menu or game setup is shown (C7). */
	Menu,
	/** Waiting for the server (start, warm-up, reconnect). */
	Connecting,
	/** The player aims and strikes (C8, C4, C5). */
	Aiming,
	/** The player places the cue ball (C11). */
	BallInHand,
	/** The player calls ball and pocket (C12). */
	CallShot,
	/** The player picks the ball to strike (C12, pooltool's pick_ball). */
	PickBall,
	/** shoot sent, waiting for the shot. */
	Shooting,
	/** The shot plays back (C2). */
	Watching,
	/** The game is over (pooltool's game_over mode). */
	GameOver,
	/** Paused (pause menu, or the window lost focus). */
	Paused,
	/** Viewer mode (C13): shots sent by pt.show(). */
	Viewer,
	/** Export mode (C14): offscreen frames for a script. */
	Export,
};

/** Which input the player controller routes (C8 owns the bindings; C9 switches the mode). */
UENUM()
enum class EPtInputMode : uint8
{
	/** Menus have the input (UI only). */
	Menu,
	/** Aim, elevation, contact point, stroke, camera. */
	Aim,
	/** Move and place the cue ball, camera. */
	BallInHand,
	/** Pick ball and pocket (call shot), or the cue ball (pick ball), camera. */
	CallShot,
	/** A shot plays: camera, pause, speed, rewind, skip. */
	Watch,
	/** Viewer mode: camera, playback, next and previous shot, Esc closes. */
	Viewer,
	/** No input (export, loading). */
	None,
};

/** Camera behaviour (C5). */
UENUM()
enum class EPtCameraMode : uint8
{
	/** Orbit around the cue ball, looking along the aim (pooltool's aim view). */
	Aim,
	/** Orbit around a point on the table (pooltool's view mode). */
	Orbit,
	/** Straight down onto the whole table. */
	Top,
	/** Free flight. */
	Free,
	/** Set from outside (protocol Camera, saved slot) and left alone. */
	Fixed,
};

/**
 * A stroke as the player sets it up: pooltool's cue parameters (CONTRACT.md 3.3, shoot).
 * C8 produces it; C4 poses the cue from it, C6 shows it, C9 sends it.
 */
USTRUCT()
struct POOLTOOLUE_API FPtStroke
{
	GENERATED_BODY()

	/** Cue speed at impact, m/s, 0 < V0 <= 15. */
	UPROPERTY()
	double V0 = 2.0;

	/** Aim angle in degrees: 0 toward pooltool's +x, 90 toward +y (PtUnits::PhiFromYaw). */
	UPROPERTY()
	double PhiDegrees = 90.0;

	/** Cue elevation in degrees, 0 level, up to 90. */
	UPROPERTY()
	double ThetaDegrees = 0.0;

	/** Side spin, -1 to 1 (+1 the ball's left side). */
	UPROPERTY()
	double A = 0.0;

	/** Top/bottom, -1 to 1 (+1 the top); a*a + b*b <= 1. */
	UPROPERTY()
	double B = 0.0;

	/** The ball to strike; empty: the state's cue_ball. */
	UPROPERTY()
	FString CueBall;
};

/** Which HUD elements are shown (pooltool's HUD settings; C7 stores them, C6 obeys). */
USTRUCT()
struct POOLTOOLUE_API FPtHudElements
{
	GENERATED_BODY()

	UPROPERTY(Config)
	bool bEnglish = true;

	UPROPERTY(Config)
	bool bJack = true;

	UPROPERTY(Config)
	bool bPower = true;

	UPROPERTY(Config)
	bool bPlayerStats = true;

	UPROPERTY(Config)
	bool bHelp = true;

	UPROPERTY(Config)
	bool bLog = true;

	UPROPERTY(Config)
	bool bLogo = true;
};

/** The gameplay settings of a new game (pooltool's gameplay settings; C7 edits, C9 sends). */
USTRUCT()
struct POOLTOOLUE_API FPtGameplaySettings
{
	GENERATED_BODY()

	/** GameTypeName: EIGHTBALL, NINEBALL, THREECUSHION, SNOOKER, SUMTOTHREE. */
	UPROPERTY(Config)
	FString GameType = TEXT("THREECUSHION");

	/** TableName; empty: the game type's default table. */
	UPROPERTY(Config)
	FString TableName;

	/** Player names in playing order; empty: pooltool's default players. */
	UPROPERTY(Config)
	TArray<FString> Players;

	UPROPERTY(Config)
	bool bEnforceRules = true;

	UPROPERTY(Config)
	bool bThreeDimensional = false;

	UPROPERTY(Config)
	bool bCueCollision = true;
};

/** The graphics settings (pooltool's graphics settings mapped onto Unreal; C7). */
USTRUCT()
struct POOLTOOLUE_API FPtGraphicsSettings
{
	GENERATED_BODY()

	/** Unreal's overall scalability level, 0 (low) to 4 (cinematic). */
	UPROPERTY(Config)
	int32 Quality = 3;

	UPROPERTY(Config)
	bool bShadows = true;

	/** Frame rate limit; 0: unlimited. */
	UPROPERTY(Config)
	int32 MaxFps = 120;

	/** Frame rate while the window is in the background; 0: unlimited. */
	UPROPERTY(Config)
	int32 InactiveFps = 30;

	/** Carom table style (C3's presets); empty: the default style. */
	UPROPERTY(Config)
	FString CaromTableStyle;

	/** Room around the table (floor, walls) shown. */
	UPROPERTY(Config)
	bool bRoom = true;
};
