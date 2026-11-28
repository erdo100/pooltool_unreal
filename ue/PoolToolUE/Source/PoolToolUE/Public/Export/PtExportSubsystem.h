// Owner: C14 (frame export). B1 wrote the stub; the public API marked frozen is called by
// others. In export mode (-PtMode=export) this subsystem binds IPtLink::OnRenderFramesRequest
// when the world begins play, builds the scene (C3), steps the player (C2,
// SetAutoAdvance(false), Seek(i / fps)), renders offscreen at the requested size (a scene
// capture into render targets), reads the pixels back, encodes them with
// PtImageFrame::Encode (gray as pooltool) and answers in parts with AnswerRenderFrames:
// N = PtProtocol::ExpectedFrameCount(t_end, fps) frames, indices from 0 without gaps.
// Needs the GPU: take the gpu lock to run it.
//
// The work runs on the core ticker in slices of about 0.1 s, one `frames` part per slice,
// so the engine keeps ticking (and the link keeps talking) during a long export.
//
// Development options (command line, export mode):
//   -PtExportPng=<dir>          also write every exported frame as a PNG (decoded from the
//                               image frame that is sent, so it shows exactly what Python gets)
//   -PtExportMockRequests=<list> with -PtMock: after the mock's own request, ask for these
//                               too, e.g. pool_pot:1280x720@30,threecushion_spin:230x144@30:gray;
//                               "[Export] mock requests done" is logged when all are answered
// Console variable pt.Export.BatchSize: frames captured before reading back (0: automatic).

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/PtLink.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtExportSubsystem.generated.h"

class IPtExportRenderer;
class FPtExportJob;

/** What the last finished request took (logged, and read by tests and tools). */
struct FPtExportStats
{
	int64 RequestId = 0;
	int32 Width = 0;
	int32 Height = 0;
	bool bGray = false;
	/** Frames sent (equal to the expected count unless the request failed). */
	int32 Frames = 0;
	int32 Parts = 0;
	/** Scene, camera, compiling and warm-up before the first frame. */
	double PrepareSeconds = 0.0;
	/** From the first capture to the last part sent. */
	double RenderSeconds = 0.0;
	/** Frames captured before reading them back. */
	int32 BatchSize = 0;
	/** Rendered at this many times the width and height, then averaged down. */
	int32 Supersample = 1;
	/** Of RenderSeconds: queuing the captures (game thread), reading back (waiting for the render thread and GPU, and downsampling), encoding. */
	double CaptureSeconds = 0.0;
	double ReadSeconds = 0.0;
	double EncodeSeconds = 0.0;
	/** The view the frames were rendered from (world), and its horizontal field of view in degrees. */
	FTransform View = FTransform::Identity;
	float FovDegrees = 0.0f;
	/** Empty on success; otherwise the error that was answered. */
	FString Error;

	double FramesPerSecond() const { return RenderSeconds > 0.0 ? Frames / RenderSeconds : 0.0; }
};

UCLASS()
class POOLTOOLUE_API UPtExportSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Frozen: render the frames of a render_frames request with id RequestId and answer through the link. */
	void RenderFrames(int64 RequestId, const FPtRenderFrames& Request, const FPtShotData& Shot);

	/** Frozen: a request is being rendered. */
	bool IsBusy() const;

	// -- Added by C14 ---------------------------------------------------------------------

	/**
	 * Answer through this link and take its render_frames requests (export mode does this
	 * with UPtLinkSubsystem's link when the world begins play; tests pass a FPtMockLink).
	 * Null unbinds.
	 */
	void SetLink(TSharedPtr<IPtLink> InLink);

	/** Render the rest of the current request now instead of on the next ticks (tests, tools). */
	void FinishNow();

	/** Replace the renderer (tests); null restores the scene-capture renderer. */
	void SetRenderer(TSharedPtr<IPtExportRenderer> InRenderer);

	/** The last finished request. */
	const FPtExportStats& GetLastStats() const { return LastStats; }

	// USubsystem / UWorldSubsystem
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	void OnRenderFramesRequest(int64 RequestId, const FPtRenderFrames& Request, const FPtShotData& Shot);
	bool Tick(float DeltaTime);
	/** Advance the current job for at most MaxSeconds (0: until it is finished). */
	void Step(double MaxSeconds);
	bool Prepare(FString& OutError);
	bool RenderBatch(FString& OutError);
	void SendPart(bool bMore);
	void Fail(const FString& Code, const FString& Message);
	void FinishJob(const FString& Error);
	IPtLink* GetLinkPtr() const;
	void StartNextMockRequest();
	void WritePng(const TArray<uint8>& ImageFrame, int32 FrameIndex) const;

	bool bBusy = false;

	TSharedPtr<IPtLink> Link;
	FDelegateHandle RequestHandle;
	TSharedPtr<IPtExportRenderer> Renderer;
	TSharedPtr<IPtExportRenderer> RendererOverride;
	TSharedPtr<FPtExportJob> Job;
	FTSTicker::FDelegateHandle TickerHandle;
	FPtExportStats LastStats;

	/** -PtExportPng; empty when off. */
	FString PngDir;
	int32 PngRequestNumber = 0;
	/** -PtExportMockRequests still to send. */
	TArray<FString> MockRequests;
	bool bMockChain = false;
};
