// Owner: D2 (look and performance). Frame-time probe for measurements; see PtPerfSubsystem.cpp.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtPerfSubsystem.generated.h"

/**
 * Measures frame time, GPU time and thread times of a running game and logs them, so that
 * the numbers of plan/wave-d/D2.md can be reproduced. Inactive unless the command line has
 * -PtPerf=<seconds per window>:
 *   -PtPerfWarmup=<s>   seconds to wait before the first window (default 10)
 *   -PtPerfWindows=<n>  windows to log (default 1)
 *   -PtQuality=<0..4>   engine scalability level (0 low, 1 medium, 2 high, 3 epic, 4 cinematic)
 *   -PtPerfQuit         quit after the last window
 * It lifts the frame rate limit (t.MaxFPS 0) while it measures and logs
 * "[Perf] quality 2: 143.2 fps (...)" per window.
 */
UCLASS()
class UPtPerfSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	void CloseWindow();

	bool bActive = false;
	bool bQuit = false;
	double WindowSeconds = 10.0;
	double WarmupSeconds = 10.0;
	int32 WindowsLeft = 1;
	int32 Quality = -1;

	double BeginTime = 0.0;
	double WindowStart = 0.0;
	double LastTime = 0.0;
	TArray<float> FrameMs;
	double GpuSum = 0.0;
	double GameSum = 0.0;
	double RenderSum = 0.0;
	int32 Samples = 0;
};
