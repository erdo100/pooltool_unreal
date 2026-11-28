// Owner: C14 (frame export). See PtExportSubsystem.h.

#include "Export/PtExportSubsystem.h"

#include "Async/ParallelFor.h"
#include "Camera/PtCameraSubsystem.h"
#include "Core/PtImageFrame.h"
#include "Core/PtLaunch.h"
#include "Core/PtLog.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Export/PtExportRenderer.h"
#include "Export/PtExportStandIns.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Link/PtLinkSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Mock/PtMockLink.h"
#include "Playback/PtPlaybackSubsystem.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"

static TAutoConsoleVariable<int32> CVarPtExportPartFrames(TEXT("pt.Export.PartFrames"), 0,
	TEXT("Frame export: at most this many frames per `frames` part (0: one part per slice of about 0.1 s)."));

namespace PtExportDetail
{
	/** Work per core tick before the engine gets the thread back. */
	constexpr double SliceSeconds = 0.1;
	/** A part is sent early when its frames reach this size. */
	constexpr int64 MaxPartBytes = 64ll * 1024 * 1024;
	/** Largest render target side. */
	constexpr int32 MaxSide = 16384;
	/** More frames than this is a mistake (fps or t_end), not an export. */
	constexpr double MaxFrames = 1.0e7;
	constexpr int32 ImageHeaderBytes = 20;
	/** Requests written with -PtExportPng in this process (every world's subsystem counts on). */
	int32 PngRequests = 0;

	bool Validate(const FPtRenderFrames& Request, const FPtShotData& Shot, FString& OutError)
	{
		if (!Shot.IsValid())
		{
			OutError = TEXT("render_frames came without a trajectory frame");
			return false;
		}
		if (Request.Width < 1 || Request.Height < 1 || Request.Width > MaxSide || Request.Height > MaxSide)
		{
			OutError = FString::Printf(TEXT("width and height must be 1 to %d, got %d x %d"), MaxSide, Request.Width, Request.Height);
			return false;
		}
		const int64 FrameBytes = static_cast<int64>(Request.Width) * Request.Height * (Request.bGray ? 1 : 3) + ImageHeaderBytes;
		if (FrameBytes > PtProtocol::MaxMessageBytes)
		{
			OutError = FString::Printf(TEXT("a %d x %d frame (%lld bytes) does not fit in one message"), Request.Width, Request.Height, FrameBytes);
			return false;
		}
		if (!(Request.Fps > 0.0) || !FMath::IsFinite(Request.Fps))
		{
			OutError = FString::Printf(TEXT("fps must be positive, got %g"), Request.Fps);
			return false;
		}
		if (Shot.Trajectory->GetEndTime() * Request.Fps > MaxFrames)
		{
			OutError = FString::Printf(TEXT("%g s at %g fps are too many frames"), Shot.Trajectory->GetEndTime(), Request.Fps);
			return false;
		}
		if (!Shot.Header.Table.IsSet() || !Shot.Header.Balls.IsSet())
		{
			OutError = TEXT("render_frames.shot needs table and balls");
			return false;
		}
		return true;
	}

	/** SpawnTable wants a TableName; a shot header only has the geometry, whose model folder is the name in lower case. */
	FString TableNameFor(const FPtTableGeometry& Geometry)
	{
		return Geometry.Model.IsSet() ? Geometry.Model->ToUpper() : FString();
	}
}

/** One render_frames request on its way. */
class FPtExportJob
{
public:
	int64 RequestId = 0;
	FPtRenderFrames Request;
	FPtShotData Shot;
	int32 NumFrames = 0;
	int32 NextFrame = 0;
	bool bPrepared = false;

	TArray<TArray<uint8>> Part;
	int64 PartBytes = 0;
	int32 FramesSent = 0;
	int32 PartsSent = 0;

	double StartSeconds = 0.0;
	double RenderStartSeconds = 0.0;
	TMap<FString, TWeakObjectPtr<AActor>> BallActors;
	FPtExportStandIns StandIns;
	FPtExportStats Stats;
	/** The warm-up read. */
	TArray<FColor> Pixels;
	/** One frame per slot of a batch, kept between batches. */
	TArray<TArray<FColor>> SlotPixels;
	bool bInTick = false;
};

void UPtExportSubsystem::RenderFrames(int64 RequestId, const FPtRenderFrames& Request, const FPtShotData& Shot)
{
	IPtLink* LinkPtr = GetLinkPtr();
	if (LinkPtr == nullptr)
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Export] render_frames %lld: no link to answer through"), RequestId);
		return;
	}
	if (bBusy)
	{
		LinkPtr->AnswerError(RequestId, PtProtocol::ErrorCode::NotAllowed, TEXT("another render_frames request is still being rendered"));
		return;
	}
	FString Error;
	if (!PtExportDetail::Validate(Request, Shot, Error) || GetWorld() == nullptr)
	{
		Error = Error.IsEmpty() ? TEXT("no world to render") : Error;
		UE_LOG(LogPoolTool, Warning, TEXT("[Export] render_frames %lld refused: %s"), RequestId, *Error);
		LastStats = FPtExportStats();
		LastStats.RequestId = RequestId;
		LastStats.Error = Error;
		LinkPtr->AnswerError(RequestId, PtProtocol::ErrorCode::InvalidField, Error);
		return;
	}

	Job = MakeShared<FPtExportJob>();
	Job->RequestId = RequestId;
	Job->Request = Request;
	Job->Shot = Shot;
	Job->NumFrames = PtProtocol::ExpectedFrameCount(Shot.Trajectory->GetEndTime(), Request.Fps);
	Job->StartSeconds = FPlatformTime::Seconds();
	Job->Stats.RequestId = RequestId;
	Job->Stats.Width = Request.Width;
	Job->Stats.Height = Request.Height;
	Job->Stats.bGray = Request.bGray;
	bBusy = true;

	PngDir.Reset();
	if (FParse::Value(FCommandLine::Get(), TEXT("-PtExportPng="), PngDir) && !PngDir.IsEmpty())
	{
		PngDir = FPaths::ConvertRelativePathToFull(PngDir);
		IFileManager::Get().MakeDirectory(*PngDir, true);
		PngRequestNumber = ++PtExportDetail::PngRequests;
	}
	UE_LOG(LogPoolTool, Log, TEXT("[Export] render_frames %lld: %d frames of %d x %d %s at %g fps (t_end %.4f s)"), RequestId,
		Job->NumFrames, Request.Width, Request.Height, Request.bGray ? TEXT("gray") : TEXT("rgb"), Request.Fps,
		Shot.Trajectory->GetEndTime());
	if (Request.bHud)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Export] hud: true is not drawn yet (it needs C6's HUD widget); the frames have no HUD"));
	}
	if (!TickerHandle.IsValid())
	{
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UPtExportSubsystem::Tick));
	}
}

bool UPtExportSubsystem::IsBusy() const
{
	return bBusy;
}

void UPtExportSubsystem::SetLink(TSharedPtr<IPtLink> InLink)
{
	if (Link.IsValid() && RequestHandle.IsValid())
	{
		Link->OnRenderFramesRequest.Remove(RequestHandle);
	}
	RequestHandle.Reset();
	Link = InLink;
	if (Link.IsValid())
	{
		RequestHandle = Link->OnRenderFramesRequest.AddUObject(this, &UPtExportSubsystem::OnRenderFramesRequest);
	}
}

void UPtExportSubsystem::SetRenderer(TSharedPtr<IPtExportRenderer> InRenderer)
{
	RendererOverride = InRenderer;
}

void UPtExportSubsystem::FinishNow()
{
	while (Job.IsValid())
	{
		Step(0.0);
	}
}

void UPtExportSubsystem::Deinitialize()
{
	bMockChain = false;
	MockRequests.Reset();
	if (Job.IsValid())
	{
		Fail(PtProtocol::ErrorCode::Internal, TEXT("Unreal is shutting down"));
	}
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	SetLink(nullptr);
	Renderer.Reset();
	RendererOverride.Reset();
	Super::Deinitialize();
}

void UPtExportSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld() || PtLaunch::GetMode() != EPtMode::Export)
	{
		return;
	}
	UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this);
	if (LinkSubsystem == nullptr)
	{
		UE_LOG(LogPoolTool, Error, TEXT("[Export] export mode without a link: nothing to render for"));
		return;
	}
	SetLink(LinkSubsystem->GetLinkRef());
	// Nobody looks at the window in export mode (Python starts Unreal offscreen): the frames
	// come from the scene capture alone, so the viewport need not draw the world as well.
	if (UGameViewportClient* Viewport = InWorld.GetGameViewport())
	{
		Viewport->bDisableWorldRendering = true;
	}
	FString Requests;
	if (LinkSubsystem->IsMock() && FParse::Value(FCommandLine::Get(), TEXT("-PtExportMockRequests="), Requests, false))
	{
		Requests.ParseIntoArray(MockRequests, TEXT(","), true);
	}
	bMockChain = LinkSubsystem->IsMock();
	UE_LOG(LogPoolTool, Log, TEXT("[Export] export mode: answering render_frames on the %s link"), *LinkSubsystem->GetLink().GetName());
}

void UPtExportSubsystem::OnRenderFramesRequest(int64 RequestId, const FPtRenderFrames& Request, const FPtShotData& Shot)
{
	RenderFrames(RequestId, Request, Shot);
}

IPtLink* UPtExportSubsystem::GetLinkPtr() const
{
	if (Link.IsValid())
	{
		return Link.Get();
	}
	UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this);
	return LinkSubsystem != nullptr ? &LinkSubsystem->GetLink() : nullptr;
}

bool UPtExportSubsystem::Tick(float /*DeltaTime*/)
{
	if (!Job.IsValid())
	{
		TickerHandle.Reset();
		return false;
	}
	const TSharedPtr<FPtExportJob> Current = Job;
	Current->bInTick = true;
	Step(PtExportDetail::SliceSeconds);
	Current->bInTick = false;
	if (!Job.IsValid())
	{
		TickerHandle.Reset();
		return false;
	}
	return true;
}

void UPtExportSubsystem::Step(double MaxSeconds)
{
	if (!Job.IsValid())
	{
		return;
	}
	const double SliceStart = FPlatformTime::Seconds();
	FString Error;
	if (!Job->bPrepared)
	{
		if (!Prepare(Error))
		{
			Fail(PtProtocol::ErrorCode::Internal, Error);
			return;
		}
		Job->bPrepared = true;
		Job->RenderStartSeconds = FPlatformTime::Seconds();
		Job->Stats.PrepareSeconds = Job->RenderStartSeconds - Job->StartSeconds;
		if (MaxSeconds > 0.0)
		{
			return; // the frames start on the next tick
		}
	}
	while (Job.IsValid() && Job->NextFrame < Job->NumFrames)
	{
		if (!RenderBatch(Error))
		{
			Fail(PtProtocol::ErrorCode::Internal, Error);
			return;
		}
		if (MaxSeconds > 0.0 && FPlatformTime::Seconds() - SliceStart >= MaxSeconds)
		{
			break;
		}
	}
	if (!Job.IsValid())
	{
		return;
	}
	const bool bDone = Job->NextFrame >= Job->NumFrames;
	if (Job->Part.Num() > 0 || bDone)
	{
		SendPart(!bDone);
	}
	if (bDone)
	{
		FinishJob(FString());
	}
}

bool UPtExportSubsystem::Prepare(FString& OutError)
{
	UWorld* World = GetWorld();
	UPtTableSubsystem* Tables = World != nullptr ? World->GetSubsystem<UPtTableSubsystem>() : nullptr;
	UPtPlaybackSubsystem* Playback = World != nullptr ? World->GetSubsystem<UPtPlaybackSubsystem>() : nullptr;
	UPtCameraSubsystem* Camera = World != nullptr ? World->GetSubsystem<UPtCameraSubsystem>() : nullptr;
	if (Tables == nullptr || Playback == nullptr || Camera == nullptr)
	{
		OutError = TEXT("the table, player or camera subsystem is missing");
		return false;
	}
	const FPtShotHeader& Header = Job->Shot.Header;
	const FPtTableGeometry& Geometry = Header.Table.GetValue();

	// The scene (C3): the table and the shot's balls at t = 0.
	Tables->ClearTable();
	APtTableActor* Table = Tables->SpawnTable(PtExportDetail::TableNameFor(Geometry), Geometry);
	Job->BallActors = Tables->SpawnShotBalls(Header.Balls.GetValue(), *Job->Shot.Trajectory, 0);
	FPtExportStandIns::DressScene(Table, Geometry, Job->BallActors);

	// The player (C2), stepped by this subsystem only.
	Playback->SetAutoAdvance(false);
	FPtPlaybackItem Item;
	Item.Trajectory = Job->Shot.Trajectory;
	Item.BallActors = Job->BallActors;
	Playback->PlayMany({Item});
	Job->StandIns.CheckPlayer(*Playback, Job->Shot.Trajectory, Job->BallActors);
	Playback->Seek(0.0);
	Job->StandIns.Apply(0.0);

	// The view (C5): the protocol camera, or Unreal's default view of the table.
	const int32 Width = Job->Request.Width;
	const int32 Height = Job->Request.Height;
	FTransform View;
	float Fov = 0.0f;
	if (Job->Request.Camera.IsSet())
	{
		Camera->ApplyCamera(Job->Request.Camera.GetValue(), static_cast<float>(Width) / Height);
		View = Camera->GetViewTransform();
		Fov = Camera->GetFieldOfView();
	}
	else
	{
		Camera->ApplyDefaultView(Geometry);
		View = Camera->GetViewTransform();
		Fov = Camera->GetFieldOfView();
		if (View.GetLocation().IsNearlyZero())
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Export] no default view of the table (C5 not built yet): framing it from behind the head rail"));
			FPtExportStandIns::FramingView(Geometry, Width, Height, View, Fov);
		}
	}
	Fov = FMath::Clamp(Fov, 1.0f, 170.0f);
	Job->Stats.View = View;
	Job->Stats.FovDegrees = Fov;

	Renderer = RendererOverride.IsValid() ? RendererOverride : TSharedPtr<IPtExportRenderer>(MakeShared<FPtSceneCaptureRenderer>());
	if (!Renderer->Begin(*World, Width, Height, View, Fov, OutError))
	{
		return false;
	}
	Job->Stats.BatchSize = Renderer->GetBatchSize();
	Job->Stats.Supersample = Renderer->GetSupersample();
	const int32 WarmUp = Renderer->GetWarmUpCaptures();
	if (WarmUp > 0)
	{
		for (int32 Index = 0; Index < WarmUp; ++Index)
		{
			Renderer->Capture(0);
		}
		if (!Renderer->Read(0, Job->Pixels, OutError))
		{
			return false;
		}
	}
	return true;
}

bool UPtExportSubsystem::RenderBatch(FString& OutError)
{
	UPtPlaybackSubsystem* Playback = GetWorld()->GetSubsystem<UPtPlaybackSubsystem>();
	const FPtRenderFrames& Request = Job->Request;
	const int32 First = Job->NextFrame;
	const int32 Count = FMath::Min(FMath::Max(1, Renderer->GetBatchSize()), Job->NumFrames - First);
	double Clock = FPlatformTime::Seconds();
	auto Lap = [&Clock](double& Into)
	{
		const double Now = FPlatformTime::Seconds();
		Into += Now - Clock;
		Clock = Now;
	};
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		// Frame i shows t = i / fps (CONTRACT.md 3.3, render_frames).
		const double Time = static_cast<double>(First + Slot) / Request.Fps;
		Playback->Seek(Time);
		Job->StandIns.Apply(Time);
		Renderer->Capture(Slot);
	}
	Lap(Job->Stats.CaptureSeconds);

	// Read back in order (the first read waits for the whole batch), then encode the batch's
	// frames in parallel: at 1280 x 720 encoding took a third of the time when done one by one.
	TArray<TArray<FColor>>& Pixels = Job->SlotPixels;
	Pixels.SetNum(FMath::Max(Pixels.Num(), Count));
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		if (!Renderer->Read(Slot, Pixels[Slot], OutError))
		{
			OutError = FString::Printf(TEXT("frame %d: %s"), First + Slot, *OutError);
			return false;
		}
	}
	Lap(Job->Stats.ReadSeconds);
	TArray<TArray<uint8>> Encoded;
	TArray<FString> Errors;
	Encoded.SetNum(Count);
	Errors.SetNum(Count);
	ParallelFor(Count, [&](int32 Slot)
	{
		PtImageFrame::Encode(Pixels[Slot], Request.Width, Request.Height, First + Slot, Request.bGray, Encoded[Slot], Errors[Slot]);
	});
	Lap(Job->Stats.EncodeSeconds);

	const int32 PartFrames = CVarPtExportPartFrames.GetValueOnGameThread();
	for (int32 Slot = 0; Slot < Count; ++Slot)
	{
		const int32 Index = First + Slot;
		if (Encoded[Slot].Num() == 0)
		{
			OutError = FString::Printf(TEXT("frame %d: %s"), Index, *Errors[Slot]);
			return false;
		}
		if (!PngDir.IsEmpty())
		{
			WritePng(Encoded[Slot], Index);
		}
		Job->PartBytes += Encoded[Slot].Num();
		Job->Part.Add(MoveTemp(Encoded[Slot]));
		Job->NextFrame = Index + 1;
		const bool bLast = Job->NextFrame >= Job->NumFrames;
		if (!bLast && (Job->PartBytes >= PtExportDetail::MaxPartBytes || (PartFrames > 0 && Job->Part.Num() >= PartFrames)))
		{
			SendPart(true);
		}
	}
	return true;
}

void UPtExportSubsystem::SendPart(bool bMore)
{
	if (IPtLink* LinkPtr = GetLinkPtr())
	{
		LinkPtr->AnswerRenderFrames(Job->RequestId, Job->Part, bMore);
	}
	Job->FramesSent += Job->Part.Num();
	++Job->PartsSent;
	Job->Part.Reset();
	Job->PartBytes = 0;
}

void UPtExportSubsystem::Fail(const FString& Code, const FString& Message)
{
	UE_LOG(LogPoolTool, Error, TEXT("[Export] render_frames %lld failed after %d of %d frames: %s"), Job->RequestId, Job->FramesSent,
		Job->NumFrames, *Message);
	if (IPtLink* LinkPtr = GetLinkPtr())
	{
		LinkPtr->AnswerError(Job->RequestId, Code, Message);
	}
	FinishJob(Message);
}

void UPtExportSubsystem::FinishJob(const FString& Error)
{
	const double Now = FPlatformTime::Seconds();
	FPtExportStats Stats = Job->Stats;
	Stats.Frames = Job->FramesSent;
	Stats.Parts = Job->PartsSent;
	Stats.RenderSeconds = Job->bPrepared ? Now - Job->RenderStartSeconds : 0.0;
	Stats.Error = Error;
	LastStats = Stats;
	if (Error.IsEmpty())
	{
		UE_LOG(LogPoolTool, Log,
			TEXT("[Export] render_frames %lld: %d frames of %d x %d %s in %d parts; prepare %.2f s, render %.2f s = %.1f frames/s (batch %d, supersample %d; capture %.2f s, read %.2f s, encode %.2f s)"),
			Stats.RequestId, Stats.Frames, Stats.Width, Stats.Height, Stats.bGray ? TEXT("gray") : TEXT("rgb"), Stats.Parts,
			Stats.PrepareSeconds, Stats.RenderSeconds, Stats.FramesPerSecond(), Stats.BatchSize, Stats.Supersample,
			Stats.CaptureSeconds, Stats.ReadSeconds, Stats.EncodeSeconds);
	}
	if (Renderer.IsValid())
	{
		Renderer->End();
	}
	if (UWorld* World = GetWorld())
	{
		if (UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>())
		{
			Playback->Stop();
			Playback->SetAutoAdvance(true);
		}
	}
	const bool bInTick = Job->bInTick;
	Job.Reset();
	bBusy = false;
	if (!bInTick && TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	StartNextMockRequest();
}

void UPtExportSubsystem::StartNextMockRequest()
{
	if (!bMockChain)
	{
		return;
	}
	UPtLinkSubsystem* LinkSubsystem = UPtLinkSubsystem::Get(this);
	while (MockRequests.Num() > 0 && LinkSubsystem != nullptr && LinkSubsystem->IsMock())
	{
		// name:WIDTHxHEIGHT@FPS[:gray]
		const FString Spec = MockRequests[0];
		MockRequests.RemoveAt(0);
		TArray<FString> Fields;
		Spec.ParseIntoArray(Fields, TEXT(":"), true);
		FString Size;
		FString FpsText;
		FString WidthText;
		FString HeightText;
		if (Fields.Num() >= 2 && Fields[1].Split(TEXT("@"), &Size, &FpsText) && Size.Split(TEXT("x"), &WidthText, &HeightText))
		{
			const bool bGray = Fields.Num() >= 3 && Fields[2] == TEXT("gray");
			const TSharedRef<FPtMockLink> Mock = StaticCastSharedRef<FPtMockLink>(LinkSubsystem->GetLinkRef());
			if (Mock->SimulateRenderFrames(Fields[0], FCString::Atoi(*WidthText), FCString::Atoi(*HeightText), FCString::Atod(*FpsText), bGray) != 0)
			{
				return; // the next one starts when this one is answered
			}
		}
		UE_LOG(LogPoolTool, Warning, TEXT("[Export] skipping mock request '%s' (expected name:WIDTHxHEIGHT@FPS[:gray])"), *Spec);
	}
	bMockChain = false;
	UE_LOG(LogPoolTool, Log, TEXT("[Export] mock requests done"));
}

void UPtExportSubsystem::WritePng(const TArray<uint8>& ImageFrame, int32 FrameIndex) const
{
	// Decode what is sent (CONTRACT.md 5), so the PNG shows exactly what Python receives.
	if (ImageFrame.Num() < PtExportDetail::ImageHeaderBytes)
	{
		return;
	}
	const uint8* Data = ImageFrame.GetData();
	const int32 Channels = Data[6] | (Data[7] << 8);
	const int32 Width = static_cast<int32>(Data[8] | (Data[9] << 8) | (Data[10] << 16) | (Data[11] << 24));
	const int32 Height = static_cast<int32>(Data[12] | (Data[13] << 8) | (Data[14] << 16) | (Data[15] << 24));
	const uint8* Pixels = Data + PtExportDetail::ImageHeaderBytes;
	if (ImageFrame.Num() != PtExportDetail::ImageHeaderBytes + Width * Height * Channels)
	{
		return;
	}
	FImage Image;
	if (Channels == 1)
	{
		Image.Init(Width, Height, ERawImageFormat::G8, EGammaSpace::sRGB);
		FMemory::Memcpy(Image.RawData.GetData(), Pixels, static_cast<SIZE_T>(Width) * Height);
	}
	else
	{
		Image.Init(Width, Height, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		uint8* Out = Image.RawData.GetData();
		for (int64 Pixel = 0; Pixel < static_cast<int64>(Width) * Height; ++Pixel)
		{
			Out[Pixel * 4 + 0] = Pixels[Pixel * 3 + 2];
			Out[Pixel * 4 + 1] = Pixels[Pixel * 3 + 1];
			Out[Pixel * 4 + 2] = Pixels[Pixel * 3 + 0];
			Out[Pixel * 4 + 3] = 255;
		}
	}
	const FString File = FPaths::Combine(PngDir, FString::Printf(TEXT("export%03d_%dx%d%s_%05d.png"), PngRequestNumber, Width, Height,
		Channels == 1 ? TEXT("_gray") : TEXT(""), FrameIndex));
	if (!FImageUtils::SaveImageByExtension(*File, Image))
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Export] cannot write %s"), *File);
	}
}
