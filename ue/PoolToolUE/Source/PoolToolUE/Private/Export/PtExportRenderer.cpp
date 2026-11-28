// Owner: C14 (frame export). See PtExportRenderer.h.

#include "Export/PtExportRenderer.h"

#include "Async/ParallelFor.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "ContentStreaming.h"
#include "Core/PtLog.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "Async/TaskGraphInterfaces.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "ShaderCompiler.h"
#endif

static TAutoConsoleVariable<int32> CVarPtExportBatchSize(TEXT("pt.Export.BatchSize"), 0,
	TEXT("Frame export: frames captured before reading them back (0: about 8 megapixels of render targets, 1 to 16)."));

static TAutoConsoleVariable<int32> CVarPtExportLumen(TEXT("pt.Export.Lumen"), 0,
	TEXT("Frame export: 1 keeps the capture's rendering state between frames and lets Lumen light the frames "
		 "(prettier, but a frame then depends on the frames before it); 0 (default) renders every frame on its own, "
		 "without Lumen, so frame i depends only on t = i / fps."));

static TAutoConsoleVariable<int32> CVarPtExportSupersample(TEXT("pt.Export.Supersample"), 0,
	TEXT("Frame export: render at this many times the width and height and average down (anti-aliasing without a history; "
		 "fine textures otherwise turn into grain). 0 (default): 2 for frames up to 640 x 400 pixels, else 1; 1: off; up to 4."));

namespace PtExportRendererDetail
{
	/** sRGB-encoded byte to linear light, and back (12-bit table), so averaging happens in linear light. */
	struct FSrgbTables
	{
		float ToLinear[256];
		uint8 ToSrgb[4096];

		FSrgbTables()
		{
			for (int32 Value = 0; Value < 256; ++Value)
			{
				const double Encoded = Value / 255.0;
				ToLinear[Value] = static_cast<float>(Encoded <= 0.04045 ? Encoded / 12.92 : FMath::Pow((Encoded + 0.055) / 1.055, 2.4));
			}
			for (int32 Index = 0; Index < 4096; ++Index)
			{
				const double Linear = Index / 4095.0;
				const double Encoded = Linear <= 0.0031308 ? Linear * 12.92 : 1.055 * FMath::Pow(Linear, 1.0 / 2.4) - 0.055;
				ToSrgb[Index] = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt32(Encoded * 255.0), 0, 255));
			}
		}
	};

	const FSrgbTables& Tables()
	{
		static const FSrgbTables Instance;
		return Instance;
	}

	/** Box-filter Factor x Factor blocks of Source (Width * Factor by Height * Factor) into Out (Width by Height). */
	void Downsample(const TArray<FColor>& Source, int32 Width, int32 Height, int32 Factor, TArray<FColor>& Out)
	{
		const FSrgbTables& Lut = Tables();
		const int32 SourceWidth = Width * Factor;
		const float Scale = 4095.0f / static_cast<float>(Factor * Factor);
		Out.SetNumUninitialized(Width * Height);
		ParallelFor(Height, [&](int32 Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				float R = 0.0f;
				float G = 0.0f;
				float B = 0.0f;
				for (int32 Dy = 0; Dy < Factor; ++Dy)
				{
					const FColor* Row = Source.GetData() + static_cast<int64>(Y * Factor + Dy) * SourceWidth + X * Factor;
					for (int32 Dx = 0; Dx < Factor; ++Dx)
					{
						R += Lut.ToLinear[Row[Dx].R];
						G += Lut.ToLinear[Row[Dx].G];
						B += Lut.ToLinear[Row[Dx].B];
					}
				}
				Out[Y * Width + X] = FColor(Lut.ToSrgb[FMath::Min(4095, FMath::RoundToInt32(R * Scale))],
					Lut.ToSrgb[FMath::Min(4095, FMath::RoundToInt32(G * Scale))], Lut.ToSrgb[FMath::Min(4095, FMath::RoundToInt32(B * Scale))], 255);
			}
		});
	}
}

FPtSceneCaptureRenderer::~FPtSceneCaptureRenderer()
{
	End();
}

int32 FPtSceneCaptureRenderer::ChooseSupersample(int32 InWidth, int32 InHeight)
{
	const int32 Forced = CVarPtExportSupersample.GetValueOnGameThread();
	int32 Factor = Forced > 0 ? FMath::Clamp(Forced, 1, 4) : (static_cast<int64>(InWidth) * InHeight <= 640 * 400 ? 2 : 1);
	// The render target may not exceed the largest texture.
	while (Factor > 1 && FMath::Max(InWidth, InHeight) * Factor > 16384)
	{
		--Factor;
	}
	return Factor;
}

void FPtSceneCaptureRenderer::MakeSceneReady(UWorld& World)
{
	// Frame 0 must show the scene as it will look, not stand-in materials: an uncooked build
	// compiles a material's shaders on demand, when it is first drawn, and draws the default
	// material until they are there (the first export of a session showed grid materials).
	const double Start = FPlatformTime::Seconds();
	TArray<UPrimitiveComponent*> Primitives;
	TSet<UMaterialInterface*> Materials;
	for (TActorIterator<AActor> It(&World); It; ++It)
	{
		TInlineComponentArray<UPrimitiveComponent*> Components(*It);
		for (UPrimitiveComponent* Component : Components)
		{
			if (Component == nullptr || !Component->IsRegistered())
			{
				continue;
			}
			Primitives.Add(Component);
			TArray<UMaterialInterface*> Used;
			Component->GetUsedMaterials(Used);
			for (UMaterialInterface* Material : Used)
			{
				if (Material != nullptr)
				{
					Materials.Add(Material);
					Materials.Add(Material->GetMaterial());
				}
			}
		}
	}
	for (UMaterialInterface* Material : Materials)
	{
		if (Material != nullptr)
		{
			Material->EnsureIsComplete();
		}
	}
#if WITH_EDITOR
	FAssetCompilingManager::Get().FinishAllCompilation();
	if (GShaderCompilingManager != nullptr)
	{
		GShaderCompilingManager->FinishAllCompilation();
	}
#endif
	// A game (not the editor) precaches each component's pipelines and creates its render
	// proxy only when they are compiled: wait for that, running the game-thread tasks that
	// recreate the proxies (at most 30 s).
	auto Precaching = [&Primitives]()
	{
		return Primitives.ContainsByPredicate([](const UPrimitiveComponent* Component)
		{
			return IsValid(Component) && Component->IsPSOPrecaching();
		});
	};
	while (Precaching() && FPlatformTime::Seconds() - Start < 30.0)
	{
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FPlatformProcess::Sleep(0.002f);
	}
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	UE_LOG(LogPoolTool, Log, TEXT("[Export] scene ready in %.2f s: %d primitives, %d materials%s"), FPlatformTime::Seconds() - Start,
		Primitives.Num(), Materials.Num(), Precaching() ? TEXT(", pipelines still compiling") : TEXT(""));
}

int32 FPtSceneCaptureRenderer::ChooseBatchSize(int32 InWidth, int32 InHeight)
{
	const int32 Forced = CVarPtExportBatchSize.GetValueOnGameThread();
	if (Forced > 0)
	{
		return FMath::Clamp(Forced, 1, 64);
	}
	const int64 Pixels = FMath::Max<int64>(1, static_cast<int64>(InWidth) * InHeight);
	return static_cast<int32>(FMath::Clamp<int64>((8ll * 1024 * 1024) / Pixels, 1, 16));
}

bool FPtSceneCaptureRenderer::Begin(UWorld& World, int32 InWidth, int32 InHeight, const FTransform& View, float FovDegrees,
	FString& OutError)
{
	End();
	Width = InWidth;
	Height = InHeight;

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASceneCapture2D* Actor = World.SpawnActor<ASceneCapture2D>(View.GetLocation(), View.Rotator(), Params);
	if (Actor == nullptr || Actor->GetCaptureComponent2D() == nullptr)
	{
		OutError = TEXT("cannot spawn the scene capture");
		return false;
	}
	CaptureActor.Reset(Actor);
	USceneCaptureComponent2D* Capture = Actor->GetCaptureComponent2D();
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	// What the player sees: the final colour after tone mapping, in display (sRGB) encoding.
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->ProjectionType = ECameraProjectionMode::Perspective;
	Capture->FOVAngle = FovDegrees; // horizontal, as the protocol's fov
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_RenderScenePrimitives;

	// Every frame on its own: no motion blur (it would blur toward the previous capture), no
	// temporal anti-aliasing (it needs a history; FXAA takes its place), and no ambient
	// occlusion, whose noise only a temporal filter removes (it covered the floor in grain).
	TArray<FEngineShowFlagsSetting> Flags;
	for (const TCHAR* Name : {TEXT("MotionBlur"), TEXT("TemporalAA"), TEXT("AmbientOcclusion"), TEXT("DistanceFieldAO")})
	{
		FEngineShowFlagsSetting Setting;
		Setting.ShowFlagName = Name;
		Setting.Enabled = false;
		Flags.Add(Setting);
	}
	Capture->SetShowFlagSettings(Flags);

	// The look of the game: a scene capture has no eye adaptation, which fixes the exposure at 1
	// and ignores the level's post process volume. The level's light is in physical units (D2,
	// Scripts/build_level.py) and its volume "PtExposure" sets a manual exposure, so the capture
	// takes that volume's settings (exposure, bloom, vignette); at exposure 1 every frame would
	// be white.
	bool bFoundExposure = false;
	for (TActorIterator<APostProcessVolume> It(&World); It; ++It)
	{
		if (It->ActorHasTag(TEXT("PtExposure")))
		{
			Capture->PostProcessSettings = It->Settings;
			Capture->PostProcessBlendWeight = 1.0f;
			Capture->ShowFlags.SetEyeAdaptation(true);
			Capture->bAlwaysPersistRenderingState = true; // an exposure needs a view state, even a manual one
			bFoundExposure = true;
			break;
		}
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Export] exposure from the level's PtExposure volume: %s"), bFoundExposure ? TEXT("yes") : TEXT("no volume, exposure 1"));

	const bool bLumen = CVarPtExportLumen.GetValueOnGameThread() != 0;
	bPersistent = bLumen;
	Capture->bAlwaysPersistRenderingState = bLumen || bFoundExposure;
	if (!bLumen)
	{
		// Lumen needs a persistent view state, which would make a frame depend on the ones
		// before it; without it the sky light, the lights and their shadows light the frame.
		FPostProcessSettings& Post = Capture->PostProcessSettings;
		Post.bOverride_DynamicGlobalIlluminationMethod = true;
		Post.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
		Post.bOverride_ReflectionMethod = true;
		Post.ReflectionMethod = EReflectionMethod::None;
		Capture->PostProcessBlendWeight = 1.0f;
	}

	Supersample = ChooseSupersample(Width, Height);
	const int32 Batch = ChooseBatchSize(Width * Supersample, Height * Supersample);
	// A non-sRGB 8-bit target with display gamma 2.2, like the back buffer: the tone mapper
	// writes display-encoded values, and ReadPixels returns them unchanged.
	const float DisplayGamma = GEngine != nullptr ? GEngine->GetDisplayGamma() : 2.2f;
	for (int32 Slot = 0; Slot < Batch; ++Slot)
	{
		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient);
		Target->TargetGamma = DisplayGamma;
		Target->ClearColor = FLinearColor::Black;
		Target->InitCustomFormat(static_cast<uint32>(Width * Supersample), static_cast<uint32>(Height * Supersample), PF_B8G8R8A8, true);
		Target->UpdateResourceImmediate(true);
		Targets.Emplace(Target);
	}
	Capture->TextureTarget = Targets[0].Get();

	MakeSceneReady(World);
	const float HalfFov = FMath::DegreesToRadians(FMath::Clamp(FovDegrees, 1.0f, 170.0f) * 0.5f);
	const float ScreenWidth = static_cast<float>(Width * Supersample);
	IStreamingManager::Get().AddViewInformation(View.GetLocation(), ScreenWidth, ScreenWidth / FMath::Tan(HalfFov), 1.0f, false, 60.0f);
	IStreamingManager::Get().StreamAllResources(5.0f);
	return true;
}

void FPtSceneCaptureRenderer::Capture(int32 Slot)
{
	if (!CaptureActor.IsValid() || !Targets.IsValidIndex(Slot))
	{
		return;
	}
	USceneCaptureComponent2D* Capture = CaptureActor->GetCaptureComponent2D();
	Capture->TextureTarget = Targets[Slot].Get();
	// CaptureScene sends the pending transform and visibility changes to the renderer first
	// (World->SendAllEndOfFrameUpdates), so it sees the balls where the player just put them.
	Capture->CaptureScene();
}

bool FPtSceneCaptureRenderer::Read(int32 Slot, TArray<FColor>& OutPixels, FString& OutError)
{
	if (!Targets.IsValidIndex(Slot))
	{
		OutError = FString::Printf(TEXT("no render target %d"), Slot);
		return false;
	}
	FTextureRenderTargetResource* Resource = Targets[Slot]->GameThread_GetRenderTargetResource();
	TArray<FColor>& Read = Supersample > 1 ? Scratch : OutPixels;
	if (Resource == nullptr || !Resource->ReadPixels(Read))
	{
		OutError = TEXT("reading the render target back failed");
		return false;
	}
	if (Read.Num() != Width * Supersample * Height * Supersample)
	{
		OutError = FString::Printf(TEXT("read %d pixels from a %d x %d render target"), Read.Num(), Width * Supersample, Height * Supersample);
		return false;
	}
	if (Supersample > 1)
	{
		PtExportRendererDetail::Downsample(Scratch, Width, Height, Supersample, OutPixels);
	}
	return true;
}

void FPtSceneCaptureRenderer::End()
{
	if (CaptureActor.IsValid())
	{
		CaptureActor->GetCaptureComponent2D()->TextureTarget = nullptr;
		const UWorld* World = CaptureActor->GetWorld();
		if (!CaptureActor->IsActorBeingDestroyed() && World != nullptr && !World->bIsTearingDown)
		{
			CaptureActor->Destroy();
		}
		CaptureActor.Reset();
	}
	for (TStrongObjectPtr<UTextureRenderTarget2D>& Target : Targets)
	{
		if (Target.IsValid())
		{
			Target->ReleaseResource();
		}
	}
	Targets.Reset();
}
