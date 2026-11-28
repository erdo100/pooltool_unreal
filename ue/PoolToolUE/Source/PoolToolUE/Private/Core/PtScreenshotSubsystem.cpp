// Core (shared, owner: the integrator). See PtScreenshotSubsystem.h.

#include "Core/PtScreenshotSubsystem.h"

#include "Core/PtLog.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/OutputDevice.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "ShaderCompiler.h"
#endif

/** Sees every log line (any thread) and remembers whether one contained the text. */
class FPtLogWatcher : public FOutputDevice
{
public:
	explicit FPtLogWatcher(const FString& InNeedle) : Needle(InNeedle) {}

	virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type /*Verbosity*/, const FName& /*Category*/) override
	{
		// The tool's own lines and the engine's echo of the command line (which may reach
		// this device only now: the log redirector delivers buffered lines later) quote the
		// wait text; they never count.
		if (Text != nullptr && FCString::Strstr(Text, *Needle) != nullptr && FCString::Strstr(Text, TEXT("[Screenshot]")) == nullptr &&
			FCString::Strstr(Text, TEXT("PtShotWaitLog")) == nullptr)
		{
			bSeen = true;
			++SeenCount;
		}
	}

	virtual bool CanBeUsedOnAnyThread() const override { return true; }
	virtual bool CanBeUsedOnMultipleThreads() const override { return true; }

	std::atomic<bool> bSeen{false};
	/** How many lines contained the text (-PtShotEachLog). */
	std::atomic<int32> SeenCount{0};

private:
	FString Needle;
};

bool UPtScreenshotSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	FString Value;
	return FParse::Value(FCommandLine::Get(), TEXT("-PtShot="), Value) && !Value.IsEmpty();
}

void UPtScreenshotSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const TCHAR* Cmd = FCommandLine::Get();
	FParse::Value(Cmd, TEXT("-PtShot="), Path);
	Path = FPaths::ConvertRelativePathToFull(Path);
	FParse::Value(Cmd, TEXT("-PtShotWaitLog="), WaitLog);
	FParse::Value(Cmd, TEXT("-PtShotViewTarget="), ViewTargetTag);
	FParse::Value(Cmd, TEXT("-PtShotFrames="), WaitFrames);
	FParse::Value(Cmd, TEXT("-PtShotSeconds="), WaitSeconds);
	FParse::Value(Cmd, TEXT("-PtShotCount="), Count);
	FParse::Value(Cmd, TEXT("-PtShotInterval="), Interval);
	FParse::Value(Cmd, TEXT("-PtShotTimeout="), Timeout);
	bEachLog = FParse::Param(Cmd, TEXT("PtShotEachLog"));
	bNoQuit = FParse::Param(Cmd, TEXT("PtShotNoQuit"));
	Count = FMath::Max(1, Count);
	// Announce before the watcher listens: the announcement contains the wait text and would
	// otherwise satisfy the wait at once (found by C1, C8 and C14 in wave C).
	UE_LOG(LogPoolTool, Log, TEXT("[Screenshot] %d shot(s) to %s, ready: %s, then %d frames and %.1f s"), Count, *Path,
		WaitLog.IsEmpty() ? TEXT("world begun play") : *WaitLog, WaitFrames, WaitSeconds);
	if (!WaitLog.IsEmpty())
	{
		Watcher = MakeShared<FPtLogWatcher>(WaitLog);
		GLog->AddOutputDevice(Watcher.Get());
	}
	CaptureHandle = UGameViewportClient::OnScreenshotCaptured().AddUObject(this, &UPtScreenshotSubsystem::OnCaptured);
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UPtScreenshotSubsystem::Tick));
}

void UPtScreenshotSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
	UGameViewportClient::OnScreenshotCaptured().Remove(CaptureHandle);
	if (Watcher.IsValid())
	{
		GLog->RemoveOutputDevice(Watcher.Get());
		Watcher.Reset();
	}
	Super::Deinitialize();
}

FString UPtScreenshotSubsystem::ShotPath(int32 Index) const
{
	if (Count == 1)
	{
		return Path;
	}
	return FPaths::Combine(FPaths::GetPath(Path), FString::Printf(TEXT("%s_%03d.%s"), *FPaths::GetBaseFilename(Path), Index + 1,
		*FPaths::GetExtension(Path)));
}

void UPtScreenshotSubsystem::ApplyFallbackViewTarget()
{
	UWorld* World = GetGameInstance()->GetWorld();
	APlayerController* Controller = World != nullptr ? World->GetFirstPlayerController() : nullptr;
	if (ViewTargetTag.IsEmpty() || Controller == nullptr)
	{
		return;
	}
	// Only when no package has set a camera: the view target is still the controller or its pawn.
	const AActor* Current = Controller->GetViewTarget();
	if (Current != nullptr && Current != Controller && Current != Controller->GetPawn())
	{
		return;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(FName(*ViewTargetTag)))
		{
			Controller->SetViewTarget(*It);
			UE_LOG(LogPoolTool, Log, TEXT("[Screenshot] viewing through %s"), *It->GetName());
			return;
		}
	}
}

bool UPtScreenshotSubsystem::Tick(float DeltaTime)
{
	if (bFinished)
	{
		return true;
	}
	Elapsed += DeltaTime;
	UWorld* World = GetGameInstance()->GetWorld();
	const bool bViewport = GEngine != nullptr && GEngine->GameViewport != nullptr && GEngine->GameViewport->Viewport != nullptr;

	if (!bTriggered)
	{
		const bool bBegun = World != nullptr && World->HasBegunPlay();
		const bool bLogSeen = !Watcher.IsValid() || Watcher->bSeen;
		if (bBegun && bLogSeen && bViewport)
		{
			bTriggered = true;
			UE_LOG(LogPoolTool, Log, TEXT("[Screenshot] ready after %.1f s"), Elapsed);
			ApplyFallbackViewTarget();
		}
		else if (Elapsed > Timeout)
		{
			Finish(false, FString::Printf(TEXT("gave up after %.0f s waiting for %s"), Timeout,
				WaitLog.IsEmpty() ? TEXT("the world to begin play") : *FString::Printf(TEXT("the log line '%s'"), *WaitLog)));
		}
		return true;
	}

	++FramesSinceTrigger;
	SecondsSinceTrigger += DeltaTime;
	SecondsSinceLastShot += DeltaTime;
	if (bWaitingForCapture)
	{
		SecondsSinceRequest += DeltaTime;
		if (SecondsSinceRequest > 15.0)
		{
			Finish(false, TEXT("the screenshot was requested but never captured"));
		}
		return true;
	}
	bool bCompiling = false;
#if WITH_EDITOR
	bCompiling = (GShaderCompilingManager != nullptr && GShaderCompilingManager->GetNumRemainingJobs() > 0) ||
		FAssetCompilingManager::Get().GetNumRemainingAssets() > 0;
#endif
	const bool bWaited = FramesSinceTrigger >= WaitFrames && SecondsSinceTrigger >= WaitSeconds && !bCompiling;
	const bool bNextLine = bEachLog && Watcher.IsValid() && Watcher->SeenCount.load() > Shots;
	const bool bIntervalOver = Shots == 0 || (bEachLog ? bNextLine : SecondsSinceLastShot >= Interval);
	if (bWaited && bIntervalOver && bViewport)
	{
		bWaitingForCapture = true;
		SecondsSinceRequest = 0.0;
		// With UI: the whole game window through Slate, so UMG widgets are in the picture.
		FScreenshotRequest::RequestScreenshot(FString(), true, false);
	}
	else if (SecondsSinceTrigger > Timeout)
	{
		Finish(false, bCompiling ? TEXT("shaders or assets were still compiling at the timeout")
			: FString::Printf(TEXT("%d of %d shot(s) taken at the timeout"), Shots, Count));
	}
	return true;
}

void UPtScreenshotSubsystem::OnCaptured(int32 Width, int32 Height, const TArray<FColor>& Pixels)
{
	if (!bWaitingForCapture || bFinished)
	{
		return;
	}
	bWaitingForCapture = false;
	FImage Image(Width, Height, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	TArray<FColor> Opaque = Pixels;
	for (FColor& Pixel : Opaque)
	{
		Pixel.A = 255; // the window's alpha is not meant for a PNG
	}
	FMemory::Memcpy(Image.RawData.GetData(), Opaque.GetData(), FMath::Min<int64>(Image.RawData.Num(), Opaque.Num() * sizeof(FColor)));
	const FString File = ShotPath(Shots);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
	if (!FImageUtils::SaveImageByExtension(*File, Image))
	{
		Finish(false, FString::Printf(TEXT("cannot write %s"), *File));
		return;
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Screenshot] wrote %s (%d x %d)"), *File, Width, Height);
	++Shots;
	SecondsSinceLastShot = 0.0;
	if (Shots >= Count)
	{
		Finish(true, FString::Printf(TEXT("%d shot(s) written"), Shots));
	}
}

void UPtScreenshotSubsystem::Finish(bool bOk, const FString& Message)
{
	bFinished = true;
	if (bOk)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[Screenshot] done: %s"), *Message);
	}
	else
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Screenshot] failed: %s"), *Message);
	}
	if (!bNoQuit || !bOk)
	{
		FPlatformMisc::RequestExit(false, TEXT("PtScreenshot"));
	}
}
