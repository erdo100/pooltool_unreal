// Core (shared, owner: the integrator). The game side of ue\tools\screenshot.ps1: exists only
// when the command line has -PtShot=<file.png>. It waits for the ready condition, then
// captures the game window with its UI (UMG included) and writes PNGs, then quits.
//
//   -PtShot=<path.png>          where to write (with -PtShotCount > 1: <path>_001.png, ...)
//   -PtShotWaitLog="<text>"     ready once a log line contains this text (else: world begun play)
//   -PtShotFrames=<n>           then wait this many frames (default 30)
//   -PtShotSeconds=<s>          and at least this many seconds (default 2)
//   -PtShotCount=<n>            number of shots (default 1), -PtShotInterval=<s> apart (default 1)
//   -PtShotEachLog              with -PtShotWaitLog: instead of the interval, one shot at each
//                               further log line with the wait text (wave D: the game's
//                               autoplay logs "[Game] autoplay snapshot" during each shot)
//   -PtShotViewTarget=<tag>     if nobody set a camera by then, view through the actor with this
//                               tag (screenshot.ps1 passes PtDefaultCamera)
//   -PtShotTimeout=<s>          give up waiting after this long (default 120)
// Before shooting it also waits until no shader or asset is compiling (editor builds).

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "PtScreenshotSubsystem.generated.h"

class FPtLogWatcher;

UCLASS()
class UPtScreenshotSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	bool Tick(float DeltaTime);
	void OnCaptured(int32 Width, int32 Height, const TArray<FColor>& Pixels);
	void ApplyFallbackViewTarget();
	FString ShotPath(int32 Index) const;
	void Finish(bool bOk, const FString& Message);

	FString Path;
	FString WaitLog;
	FString ViewTargetTag;
	int32 WaitFrames = 30;
	double WaitSeconds = 2.0;
	int32 Count = 1;
	double Interval = 1.0;
	double Timeout = 120.0;
	bool bEachLog = false;
	/** -PtShotNoQuit (wave E): keep running after the last picture (the package smoke test's autoplay ends the game). */
	bool bNoQuit = false;

	TSharedPtr<FPtLogWatcher> Watcher;
	FTSTicker::FDelegateHandle TickerHandle;
	FDelegateHandle CaptureHandle;
	double Elapsed = 0.0;
	bool bTriggered = false;
	int32 FramesSinceTrigger = 0;
	double SecondsSinceTrigger = 0.0;
	int32 Shots = 0;
	bool bWaitingForCapture = false;
	double SecondsSinceRequest = 0.0;
	double SecondsSinceLastShot = 0.0;
	bool bFinished = false;
};
