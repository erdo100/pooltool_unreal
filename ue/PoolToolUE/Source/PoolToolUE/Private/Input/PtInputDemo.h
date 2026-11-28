// Owner: C8 (input and stroke). The input demo (-PtDemo=Input, WAVE_C.md section 7): a
// self-check of the game's real input path, which the headless tests cannot reach (a local
// player, UEnhancedInputLocalPlayerSubsystem, a viewport). It puts a cue ball down, steps
// through the modes, injects keys and mouse motion into the player controller as simulated
// key events, logs one line per check ("[Input] demo check ... ok|FAILED") and then
// "[Input] demo ready". Run it with
//   ue\tools\screenshot.ps1 -Out <png> -WaitLog '[Input] demo ready' -GameArgs '-PtMock -PtDemo=Input'
// and read the game log (ue\PoolToolUE\Saved\Logs\tools\screenshot-<png name>.log).

#pragma once

#include "CoreMinimal.h"
#include "Core/PtTypes.h"
#include "Engine/TimerHandle.h"
#include "UObject/Object.h"

#include "PtInputDemo.generated.h"

class APtPlayerController;
class UPtInputSubsystem;

UCLASS(Transient)
class UPtInputDemo : public UObject
{
	GENERATED_BODY()

public:
	/** Whether this process runs the input demo (-PtDemo=Input). */
	static bool IsRequested();

	void Start(UWorld& World, UPtInputSubsystem& Input);

private:
	void Step();
	void Check(const TCHAR* What, bool bOk, const FString& Detail = FString());
	void Finish();
	void HandleShoot(const FPtStroke& Stroke);
	void HandlePause();
	void HandleConfirm();

	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<UPtInputSubsystem> Input;
	FTimerHandle Timer;
	int32 StepIndex = 0;
	int32 Shots = 0;
	int32 Pauses = 0;
	int32 Confirms = 0;
	int32 Failures = 0;
	double PhiBefore = 0.0;
};
