// Owner: C8 (input and stroke). The controls of the game, the keys that work them in each
// input mode, and pooltool's sensitivities.
//
// One table (PtInput::GetKeyBindings) is the single source of the key map: the player
// controller builds its Enhanced Input mapping contexts from it, UPtInputSubsystem only
// acts on a control in the modes the table lists for it, and the help overlay (C6) can
// print it. The keys are pooltool's (pooltool/ani/modes/*.py, help text in
// pooltool/ani/hud.py), so that pooltool players feel at home; the few additions (mouse
// wheel, right and middle drag where the cursor is visible, Alt for a free cursor,
// camera slots chosen with the pointer) are marked in the descriptions.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "InputCoreTypes.h"

#include "PtInputControls.generated.h"

/** Everything the player can press or hold. Mouse motion and the wheel are separate (PtInput::GetAxisBindings). */
UENUM()
enum class EPtInputControl : uint8
{
	/** Esc: OnCancel (leave a mode, pause menu, close the viewer). */
	Cancel,
	/** h: OnToggleHelp. */
	Help,
	/** Hold the left mouse button and move the mouse: zoom (pooltool). */
	Zoom,
	/** v: Aim: switch to the view (camera orbits, cue still); hold v and move the mouse: pan. */
	Move,
	/** Hold f: precise aiming, fine scrubbing. */
	Fine,
	/** Hold 1, point at one of nine slots across the window, release: save the camera there. */
	CameraSave,
	/** Hold 2, point, release: load that camera slot. */
	CameraLoad,
	/** Hold left Alt: show the cursor (to click buttons) while the mouse otherwise steers. Addition. */
	FreeCursor,
	/** a: Aim: back from the view to aiming. Watch: end the playback and take the next shot. */
	AimKey,
	/** Hold t and move the mouse: raise or lower the head (camera height only). */
	Head,
	/** Hold j: turn the cue left. */
	RotateLeft,
	/** Hold k: turn the cue right. */
	RotateRight,
	/** Hold b and move the mouse: cue elevation. */
	Elevation,
	/** Hold e and move the mouse: contact point (english). */
	English,
	/** Hold x and move the mouse: power. */
	Power,
	/** Hold s, move the mouse down then up: stroke; striking the ball shoots with the stroke's speed. */
	Stroke,
	/** Space: shoot with the power set (pooltool's exec_shot). */
	Shoot,
	/** p (on release): previous shot. */
	PreviousShot,
	/** n (on release): next shot. */
	NextShot,
	/** g: Aim: ask for ball in hand. Ball in hand: releasing g leaves it (pooltool's hold g). */
	BallInHand,
	/** c: Aim: ask to call the shot. Call shot: releasing c leaves it. */
	CallShot,
	/** q: Aim: ask to pick the ball to strike. Call shot (pick ball): releasing q leaves it. */
	PickBall,
	/** Left click or Enter (on release): OnConfirm (place the ball, take the ball or pocket); Enter also in Watch (game over). */
	Confirm,
	/** Hold the right mouse button and move the mouse: rotate the camera. Addition (the cursor is visible there). */
	Orbit,
	/** Hold the middle mouse button and move the mouse: pan. Addition. */
	Pan,
	/** Space: pause or resume the playback. */
	TogglePause,
	/** Up arrow: playback faster. */
	Faster,
	/** Down arrow: playback slower. */
	Slower,
	/** Hold the left arrow: step the playback back. */
	ScrubBack,
	/** Hold the right arrow: step the playback forward. */
	ScrubForward,
	/** r: replay the shot from its start (OnRewind). */
	Restart,
	/** z: undo the shot. */
	Undo,
	/** Enter (on release): parallel mode on or off (viewer). */
	Parallel,

	Count UMETA(Hidden)
};

/** Where the aim mode is (pooltool's aim, view and stroke modes, all inside EPtInputMode::Aim). */
UENUM()
enum class EPtAimStage : uint8
{
	/** The mouse turns the cue and the camera follows it (pooltool's aim mode). */
	Aim,
	/** The mouse orbits the camera, the cue stays (pooltool's view mode, key v; a returns). */
	View,
	/** s is held: the mouse draws the cue back and pushes it through (pooltool's stroke mode). */
	Stroke,
};

/** The camera slot choice while 1 or 2 is held. */
UENUM()
enum class EPtCameraSlotAction : uint8
{
	None,
	Save,
	Load,
};

/** One row of the key map. */
struct POOLTOOLUE_API FPtKeyBinding
{
	EPtInputControl Control = EPtInputControl::Cancel;
	FKey Key;
	/** Bit (1 << EPtInputMode) for every input mode in which the key works. */
	uint32 Modes = 0;
	/** What the key does, for the help overlay and the report. */
	const TCHAR* Description = TEXT("");
};

/** Mouse motion and wheel rows of the key map. */
enum class EPtInputAxis : uint8
{
	/** Mouse motion (MouseX, MouseY). */
	Look,
	/** Mouse wheel: zoom. Addition. */
	Wheel,
};

struct POOLTOOLUE_API FPtAxisBinding
{
	EPtInputAxis Axis = EPtInputAxis::Look;
	FKey Key;
	/** MouseY goes into the Y of the Look action. */
	bool bSwizzleToY = false;
	uint32 Modes = 0;
	const TCHAR* Description = TEXT("");
};

namespace PtInput
{
	constexpr uint32 ModeBit(EPtInputMode Mode)
	{
		return 1u << static_cast<uint32>(Mode);
	}

	/** The key map: every control, its keys and the modes they work in. */
	POOLTOOLUE_API const TArray<FPtKeyBinding>& GetKeyBindings();

	/** Mouse motion and wheel. */
	POOLTOOLUE_API const TArray<FPtAxisBinding>& GetAxisBindings();

	/** Whether Control does anything in Mode. */
	POOLTOOLUE_API bool IsControlInMode(EPtInputControl Control, EPtInputMode Mode);

	/** Whether mouse motion (Look) or the wheel is read in Mode. */
	POOLTOOLUE_API bool IsAxisInMode(EPtInputAxis Axis, EPtInputMode Mode);

	/** The control's name, e.g. "Shoot". */
	POOLTOOLUE_API FString ControlName(EPtInputControl Control);

	/** The mode's name, e.g. "BallInHand". */
	POOLTOOLUE_API FString ModeName(EPtInputMode Mode);

	/** The modes the player controller has a mapping context for (all but None). */
	POOLTOOLUE_API const TArray<EPtInputMode>& ModesWithInput();
}

/**
 * pooltool's numbers (pooltool/ani/constants.py and the modes), in pooltool's units.
 * Mouse motion is measured as pooltool measures it: in units of half the window (Panda3D's
 * normalised mouse coordinates run from -1 to 1 across the window), x to the right, y up.
 */
namespace PtInputTuning
{
	inline constexpr double ZoomSensitivity = 0.3;
	/** The camera stays this many degrees above the cue (min_camera). */
	inline constexpr double MinCameraAboveCueDegrees = 2.0;
	/** Largest contact point offset |(a, b)| (max_english). */
	inline constexpr double MaxEnglish = 0.6;
	/** m/s of V0 per unit of mouse motion. */
	inline constexpr double PowerSensitivity = 2.0;
	/** Degrees of elevation per unit of mouse motion. */
	inline constexpr double ElevateSensitivity = 13.0;
	/** Metres of cue tip offset per unit of mouse motion. */
	inline constexpr double EnglishSensitivity = 0.1;
	inline constexpr double RotateSensitivityX = 19.0;
	inline constexpr double RotateSensitivityY = 5.0;
	inline constexpr double RotateFineSensitivityX = 2.0;
	inline constexpr double RotateFineSensitivityY = 0.0;
	/** Metres of pan per unit of mouse motion. */
	inline constexpr double MoveSensitivityMetres = 0.6;
	/** Metres of cue travel per unit of mouse motion. */
	inline constexpr double StrokeSensitivity = 0.4;
	inline constexpr double MinStrokeSpeed = 0.05;
	inline constexpr double MaxStrokeSpeed = 7.0;
	/** The cue draws back at most this fraction of its length. */
	inline constexpr double BackstrokeFraction = 0.5;
	/** pooltool's pool and carom cue (snooker's is 1.475 m). */
	inline constexpr double CueLengthMetres = 1.4732;
	/** Every pooltool cue's tip radius. */
	inline constexpr double TipRadiusMetres = 0.0106045;
	inline constexpr double MaxElevationDegrees = 89.9;
	/** No camera rotation this long after a shot starts playing. */
	inline constexpr double RotateDowntimeSeconds = 0.3;
	/** Within this many degrees of the lowest elevation the cue sticks to it. */
	inline constexpr double MagnetThresholdDegrees = 0.2;
	/** pooltool turns 2 (fine 0.1) degrees per frame at its 45 frames per second. */
	inline constexpr double KeyboardRotationDegreesPerSecond = 2.0 * 45.0;
	inline constexpr double KeyboardRotationFineDegreesPerSecond = 0.1 * 45.0;
	/** pooltool scrubs 0.03 (fine 0.008) playback seconds per frame at 45 frames per second, times the playback speed. */
	inline constexpr double ScrubSecondsPerSecond = 0.03 * 45.0;
	inline constexpr double ScrubFineSecondsPerSecond = 0.008 * 45.0;
	/** V0 is the cue's mean speed over this window before it meets the ball. */
	inline constexpr double StrokeV0WindowSeconds = 0.1;
	/** A stroke needs at least this many frames and this long from the backswing to the strike. */
	inline constexpr int32 StrokeMinSamples = 10;
	inline constexpr double StrokeMinSeconds = 0.3;
	/** pooltool's V0 when a stroke's speed cannot be measured. */
	inline constexpr double StrokeFallbackV0 = 0.1;
	inline constexpr double DefaultBallRadiusMetres = 0.028575;
	/** Zoom per wheel step (addition; pooltool zooms only by dragging). */
	inline constexpr double WheelZoomPerStep = 0.1;
	/** pooltool's default window, for mouse motion when there is no viewport (tests). */
	inline constexpr double ReferenceViewportWidth = 1152.0;
	inline constexpr double ReferenceViewportHeight = 720.0;
	inline constexpr int32 CameraSlots = 9;
}
