// Owner: C8 (input and stroke). The key map; see PtInputControls.h.

#include "Input/PtInputControls.h"

namespace PtInputKeyMapDetail
{
	constexpr uint32 Menu = PtInput::ModeBit(EPtInputMode::Menu);
	constexpr uint32 Aim = PtInput::ModeBit(EPtInputMode::Aim);
	constexpr uint32 Hand = PtInput::ModeBit(EPtInputMode::BallInHand);
	constexpr uint32 Call = PtInput::ModeBit(EPtInputMode::CallShot);
	constexpr uint32 Watch = PtInput::ModeBit(EPtInputMode::Watch);
	constexpr uint32 Viewer = PtInput::ModeBit(EPtInputMode::Viewer);

	/** The modes with a relative (hidden, captured) mouse, as pooltool's aim, view and shot modes. */
	constexpr uint32 Steering = Aim | Watch | Viewer;
	/** The modes with a visible pointer on the cloth. */
	constexpr uint32 Pointing = Hand | Call;
	constexpr uint32 Playing = Watch | Viewer;
	constexpr uint32 Camera = Steering | Pointing;

	TArray<FPtKeyBinding> MakeKeyBindings()
	{
		using C = EPtInputControl;
		return {
			{C::Cancel, EKeys::Escape, Menu | Camera, TEXT("Back: leave a mode, pause menu, close the viewer")},
			{C::Help, EKeys::H, Camera, TEXT("Toggle the help")},

			{C::Zoom, EKeys::LeftMouseButton, Steering, TEXT("Hold + mouse: zoom")},
			{C::Move, EKeys::V, Steering, TEXT("Aim: view the table (a returns); hold + mouse: pan")},
			{C::Fine, EKeys::F, Steering, TEXT("Hold: precise aiming, fine rewind and fast forward")},
			{C::CameraSave, EKeys::One, Steering, TEXT("Hold, point at a slot (1 to 9 across the window), release: save the camera")},
			{C::CameraLoad, EKeys::Two, Steering, TEXT("Hold, point at a slot, release: load the camera")},
			{C::FreeCursor, EKeys::LeftAlt, Steering, TEXT("Hold: show the cursor to click buttons (addition)")},

			{C::AimKey, EKeys::A, Aim | Watch, TEXT("Aim: back to aiming; watching: take the next shot")},
			{C::Head, EKeys::T, Aim, TEXT("Hold + mouse: raise the head")},
			{C::RotateLeft, EKeys::J, Aim, TEXT("Hold: turn the cue left")},
			{C::RotateRight, EKeys::K, Aim, TEXT("Hold: turn the cue right")},
			{C::Elevation, EKeys::B, Aim, TEXT("Hold + mouse: elevate the cue")},
			{C::English, EKeys::E, Aim, TEXT("Hold + mouse: apply english")},
			{C::Power, EKeys::X, Aim, TEXT("Hold + mouse: adjust power")},
			{C::Stroke, EKeys::S, Aim, TEXT("Hold, move the mouse down then up: stroke")},
			{C::Shoot, EKeys::SpaceBar, Aim, TEXT("Shoot with the power set")},
			{C::PreviousShot, EKeys::P, Aim | Playing, TEXT("Previous shot")},
			{C::NextShot, EKeys::N, Playing, TEXT("Next shot")},
			{C::BallInHand, EKeys::G, Aim | Hand, TEXT("Move a ball (hold; release leaves)")},
			{C::CallShot, EKeys::C, Aim | Call, TEXT("Call the shot (hold; release leaves)")},
			{C::PickBall, EKeys::Q, Aim | Call, TEXT("Cue a different ball (hold; release leaves)")},

			{C::Confirm, EKeys::LeftMouseButton, Pointing, TEXT("Click: place the ball, take the ball or pocket")},
			{C::Confirm, EKeys::Enter, Pointing | Watch, TEXT("Confirm; watching: go on after the game is over (addition)")},
			{C::Orbit, EKeys::RightMouseButton, Pointing, TEXT("Hold + mouse: rotate the camera (addition)")},
			{C::Pan, EKeys::MiddleMouseButton, Pointing, TEXT("Hold + mouse: pan (addition)")},

			{C::TogglePause, EKeys::SpaceBar, Playing, TEXT("Pause the shot")},
			{C::Faster, EKeys::Up, Playing, TEXT("Speed up")},
			{C::Slower, EKeys::Down, Playing, TEXT("Slow down")},
			{C::ScrubBack, EKeys::Left, Playing, TEXT("Hold: rewind")},
			{C::ScrubForward, EKeys::Right, Playing, TEXT("Hold: fast forward")},
			{C::Restart, EKeys::R, Playing, TEXT("Replay the shot")},
			{C::Undo, EKeys::Z, Watch, TEXT("Undo the shot")},
			{C::Parallel, EKeys::Enter, Viewer, TEXT("Parallel mode on or off")},
		};
	}

	TArray<FPtAxisBinding> MakeAxisBindings()
	{
		return {
			{EPtInputAxis::Look, EKeys::MouseX, false, Camera, TEXT("Mouse: aim, rotate the camera")},
			{EPtInputAxis::Look, EKeys::MouseY, true, Camera, TEXT("Mouse: aim, rotate the camera")},
			{EPtInputAxis::Wheel, EKeys::MouseWheelAxis, false, Camera, TEXT("Wheel: zoom (addition)")},
		};
	}
}

namespace PtInput
{
	const TArray<FPtKeyBinding>& GetKeyBindings()
	{
		static const TArray<FPtKeyBinding> Bindings = PtInputKeyMapDetail::MakeKeyBindings();
		return Bindings;
	}

	const TArray<FPtAxisBinding>& GetAxisBindings()
	{
		static const TArray<FPtAxisBinding> Bindings = PtInputKeyMapDetail::MakeAxisBindings();
		return Bindings;
	}

	bool IsControlInMode(EPtInputControl Control, EPtInputMode Mode)
	{
		const uint32 Bit = ModeBit(Mode);
		for (const FPtKeyBinding& Binding : GetKeyBindings())
		{
			if (Binding.Control == Control && (Binding.Modes & Bit) != 0)
			{
				return true;
			}
		}
		return false;
	}

	bool IsAxisInMode(EPtInputAxis Axis, EPtInputMode Mode)
	{
		const uint32 Bit = ModeBit(Mode);
		for (const FPtAxisBinding& Binding : GetAxisBindings())
		{
			if (Binding.Axis == Axis && (Binding.Modes & Bit) != 0)
			{
				return true;
			}
		}
		return false;
	}

	FString ControlName(EPtInputControl Control)
	{
		return StaticEnum<EPtInputControl>()->GetNameStringByValue(static_cast<int64>(Control));
	}

	FString ModeName(EPtInputMode Mode)
	{
		return StaticEnum<EPtInputMode>()->GetNameStringByValue(static_cast<int64>(Mode));
	}

	const TArray<EPtInputMode>& ModesWithInput()
	{
		static const TArray<EPtInputMode> Modes = {
			EPtInputMode::Menu,
			EPtInputMode::Aim,
			EPtInputMode::BallInHand,
			EPtInputMode::CallShot,
			EPtInputMode::Watch,
			EPtInputMode::Viewer,
		};
		return Modes;
	}
}
