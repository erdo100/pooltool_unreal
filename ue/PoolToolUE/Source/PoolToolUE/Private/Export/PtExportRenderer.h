// Owner: C14 (frame export). How the export turns the scene into pixels.
//
// The export loop (PtExportSubsystem.cpp) moves the scene to frame i, calls Capture(slot)
// for up to GetBatchSize() frames, then Read(slot) for each: capturing a batch before the
// first read lets the render thread and the GPU work through the batch in one go, and only
// the first read of a batch waits for them.
//
// FPtSceneCaptureRenderer is the real one: a scene capture (final colour after tone
// mapping, as the game shows it) into one render target per slot. Tests may install a fake
// through UPtExportSubsystem::SetRenderer (headless, no GPU).

#pragma once

#include "CoreMinimal.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "UObject/StrongObjectPtr.h"

class UWorld;

class IPtExportRenderer
{
public:
	virtual ~IPtExportRenderer() = default;

	/** Get ready for Width x Height frames seen from View (world) with a horizontal field of view in degrees. */
	virtual bool Begin(UWorld& World, int32 Width, int32 Height, const FTransform& View, float FovDegrees, FString& OutError) = 0;

	/** Frames captured before they are read back. */
	virtual int32 GetBatchSize() const = 0;

	/** Captures of the first frame to make (and drop) before frame 0, so caches and pipelines are warm. */
	virtual int32 GetWarmUpCaptures() const { return 0; }

	/** Frames are rendered at this many times their width and height and averaged down. */
	virtual int32 GetSupersample() const { return 1; }

	/** Capture the scene as it is now into Slot (0 .. GetBatchSize() - 1). */
	virtual void Capture(int32 Slot) = 0;

	/** Read Slot back: Width x Height pixels, top row first. */
	virtual bool Read(int32 Slot, TArray<FColor>& OutPixels, FString& OutError) = 0;

	/** Release what Begin made. */
	virtual void End() = 0;
};

class FPtSceneCaptureRenderer : public IPtExportRenderer
{
public:
	virtual ~FPtSceneCaptureRenderer() override;

	virtual bool Begin(UWorld& World, int32 Width, int32 Height, const FTransform& View, float FovDegrees, FString& OutError) override;
	virtual int32 GetBatchSize() const override { return Targets.Num(); }
	virtual int32 GetWarmUpCaptures() const override { return bPersistent ? 8 : 1; }
	virtual void Capture(int32 Slot) override;
	virtual bool Read(int32 Slot, TArray<FColor>& OutPixels, FString& OutError) override;
	virtual void End() override;

	/** The batch size for Width x Height: pt.Export.BatchSize, else about 8 megapixels of targets, 1 to 16. */
	static int32 ChooseBatchSize(int32 Width, int32 Height);

	/** The supersampling factor for Width x Height: pt.Export.Supersample, else 2 up to 640 x 400, else 1. */
	static int32 ChooseSupersample(int32 Width, int32 Height);

	virtual int32 GetSupersample() const override { return Supersample; }

	/** Compile the shaders every primitive of World needs and wait until their render proxies exist. */
	static void MakeSceneReady(UWorld& World);

private:
	TStrongObjectPtr<ASceneCapture2D> CaptureActor;
	TArray<TStrongObjectPtr<UTextureRenderTarget2D>> Targets;
	int32 Width = 0;
	int32 Height = 0;
	/** pt.Export.Lumen: the capture keeps its rendering state between frames. */
	bool bPersistent = false;
	/** Render targets are this many times the frame's width and height. */
	int32 Supersample = 1;
	/** The full-size pixels of a supersampled read. */
	TArray<FColor> Scratch;
};
