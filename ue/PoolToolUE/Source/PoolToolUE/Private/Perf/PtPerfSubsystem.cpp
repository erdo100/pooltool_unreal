// Owner: D2 (look and performance). See PtPerfSubsystem.h.

#include "Perf/PtPerfSubsystem.h"

#include "Core/PtLog.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "RenderTimer.h"
#include "Scalability.h"

bool UPtPerfSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game;
}

TStatId UPtPerfSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPtPerfSubsystem, STATGROUP_Tickables);
}

void UPtPerfSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	const TCHAR* Command = FCommandLine::Get();
	if (!InWorld.IsGameWorld() || !FParse::Value(Command, TEXT("-PtPerf="), WindowSeconds))
	{
		return;
	}
	WarmupSeconds = 10.0;
	FParse::Value(Command, TEXT("-PtPerfWarmup="), WarmupSeconds);
	FParse::Value(Command, TEXT("-PtPerfWindows="), WindowsLeft);
	FParse::Value(Command, TEXT("-PtQuality="), Quality);
	bQuit = FParse::Param(Command, TEXT("PtPerfQuit"));
	if (Quality >= 0)
	{
		Scalability::FQualityLevels Levels;
		Levels.SetFromSingleQualityLevel(FMath::Clamp(Quality, 0, 4));
		Scalability::SetQualityLevels(Levels, true);
	}
	bActive = true;
	BeginTime = FPlatformTime::Seconds();
	WindowStart = BeginTime + WarmupSeconds;
	LastTime = BeginTime;
	UE_LOG(LogPoolTool, Display, TEXT("[Perf] probe on: quality %d, warmup %.0f s, %d window(s) of %.0f s"), Quality, WarmupSeconds, WindowsLeft, WindowSeconds);
}

void UPtPerfSubsystem::Tick(float DeltaTime)
{
	if (!bActive)
	{
		return;
	}
	// The user settings class sets t.MaxFPS when the window (de)activates; lift it for good.
	if (IConsoleVariable* MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
	{
		MaxFps->Set(0.0f, ECVF_SetByConsole);
	}
	if (IConsoleVariable* VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync")))
	{
		VSync->Set(0, ECVF_SetByConsole);
	}
	const double Now = FPlatformTime::Seconds();
	const double Step = Now - LastTime;
	LastTime = Now;
	if (Now < WindowStart)
	{
		return;
	}
	FrameMs.Add(static_cast<float>(Step * 1000.0));
	GpuSum += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	GameSum += FPlatformTime::ToMilliseconds(GGameThreadTime);
	RenderSum += FPlatformTime::ToMilliseconds(GRenderThreadTime);
	++Samples;
	if (Now - WindowStart >= WindowSeconds)
	{
		CloseWindow();
	}
}

void UPtPerfSubsystem::CloseWindow()
{
	if (Samples > 0)
	{
		TArray<float> Sorted = FrameMs;
		Sorted.Sort();
		double Total = 0.0;
		for (const float Ms : Sorted)
		{
			Total += Ms;
		}
		const double AverageMs = Total / Sorted.Num();
		// 1% low: the fps of the slowest percent of frames.
		const int32 Slow = FMath::Max(0, Sorted.Num() - FMath::Max(1, Sorted.Num() / 100));
		double SlowSum = 0.0;
		for (int32 Index = Slow; Index < Sorted.Num(); ++Index)
		{
			SlowSum += Sorted[Index];
		}
		const double SlowMs = SlowSum / (Sorted.Num() - Slow);
		UE_LOG(LogPoolTool, Display,
			TEXT("[Perf] quality %d: %.1f fps (frame %.2f ms avg, %.2f ms max, 1%% low %.1f fps), gpu %.2f ms, game thread %.2f ms, render thread %.2f ms, %d frames in %.1f s"),
			Quality, 1000.0 / AverageMs, AverageMs, Sorted.Last(), 1000.0 / SlowMs, GpuSum / Samples, GameSum / Samples, RenderSum / Samples, Sorted.Num(), Total / 1000.0);
	}
	FrameMs.Reset();
	GpuSum = GameSum = RenderSum = 0.0;
	Samples = 0;
	WindowStart = FPlatformTime::Seconds();
	if (--WindowsLeft <= 0)
	{
		bActive = false;
		UE_LOG(LogPoolTool, Display, TEXT("[Perf] done"));
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false);
		}
	}
}
