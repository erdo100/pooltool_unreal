// Core tests (owner: the integrator). The one rendering test of the skeleton: it proves
// that `run_tests.ps1 -Gpu` gives an editor with a real GPU (offscreen) and that pixels
// come back from a render target, as frame export (C14) needs. Named PoolToolGpu.* so the
// headless run (-nullrhi) never picks it up.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtImageFrame.h"
#include "DynamicRHI.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Misc/App.h"
#include "TextureResource.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtGpuRenderTargetTest, "PoolToolGpu.Core.RenderTarget", PtTestFlags)

bool FPtGpuRenderTargetTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("this editor can render (run with run_tests.ps1 -Gpu)"), FApp::CanEverRender() && GDynamicRHI != nullptr))
	{
		return false;
	}
	const FString Rhi = GDynamicRHI->GetName();
	AddInfo(TEXT("RHI: ") + Rhi);
	TestFalse(TEXT("a real RHI, not the null one"), Rhi.Contains(TEXT("Null")));

	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>();
	Target->ClearColor = FLinearColor(1.0f, 0.5f, 0.0f, 1.0f);
	Target->InitCustomFormat(64, 32, PF_B8G8R8A8, true);
	Target->UpdateResourceImmediate(true);
	FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
	TArray<FColor> Pixels;
	if (!TestTrue(TEXT("read back"), Resource != nullptr && Resource->ReadPixels(Pixels)))
	{
		return false;
	}
	TestEqual(TEXT("pixel count"), Pixels.Num(), 64 * 32);
	TestTrue(FString::Printf(TEXT("clear colour came back (R %d, G %d, B %d)"), Pixels[0].R, Pixels[0].G, Pixels[0].B),
		Pixels[0].R == 255 && Pixels[0].G >= 120 && Pixels[0].G <= 200 && Pixels[0].B == 0);

	TArray<uint8> Frame;
	FString Error;
	TestTrue(TEXT("encodes as an image frame"), PtImageFrame::Encode(Pixels, 64, 32, 0, false, Frame, Error) && Frame.Num() == 20 + 64 * 32 * 3);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
