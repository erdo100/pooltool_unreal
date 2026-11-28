// Owner: C14 (frame export). Helpers shared by the export's headless and GPU tests.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Mock/PtMockLink.h"

namespace PtExportTest
{
	/** Image frame header fields (CONTRACT.md 5). */
	struct FHeader
	{
		int32 Channels = 0;
		int32 Width = 0;
		int32 Height = 0;
		int32 Index = 0;
	};

	/** Read an image frame's header; false unless the magic, version and size are right. */
	inline bool ReadHeader(const TArray<uint8>& Bytes, FHeader& Out)
	{
		if (Bytes.Num() < 20 || FMemory::Memcmp(Bytes.GetData(), "PTIM", 4) != 0 || (Bytes[4] | (Bytes[5] << 8)) != 1)
		{
			return false;
		}
		auto U32 = [&Bytes](int32 At)
		{
			return static_cast<int32>(Bytes[At] | (Bytes[At + 1] << 8) | (Bytes[At + 2] << 16) | (Bytes[At + 3] << 24));
		};
		Out.Channels = Bytes[6] | (Bytes[7] << 8);
		Out.Width = U32(8);
		Out.Height = U32(12);
		Out.Index = U32(16);
		return Bytes.Num() == 20 + Out.Width * Out.Height * Out.Channels;
	}

	/** A connected export-mode mock with automatic delivery off. */
	inline TSharedRef<FPtMockLink> MakeExportMock()
	{
		TSharedRef<FPtMockLink> Mock = MakeShared<FPtMockLink>();
		Mock->SetAutoFlush(false);
		FPtLinkOptions Options;
		Options.Mode = EPtMode::Export;
		Mock->Connect(Options);
		Mock->Flush();
		return Mock;
	}

	/** A render_frames request for a golden shot as the mock sends it (from a mock nobody else listens to). */
	inline bool MakeRequest(const FString& Fixture, int32 Width, int32 Height, double Fps, bool bGray, FPtRenderFrames& OutRequest,
		FPtShotData& OutShot)
	{
		TSharedRef<FPtMockLink> Source = MakeExportMock();
		bool bGot = false;
		Source->OnRenderFramesRequest.AddLambda([&](int64, const FPtRenderFrames& Request, const FPtShotData& Shot)
		{
			OutRequest = Request;
			OutShot = Shot;
			bGot = true;
		});
		Source->SimulateRenderFrames(Fixture, Width, Height, Fps, bGray);
		Source->Flush();
		return bGot;
	}

	/**
	 * The stand-ins (PtExportStandIns.h) warn once per request while C2, C3 or C5 are stubs,
	 * and are silent once those packages are merged: ignore their lines either way.
	 */
	inline void IgnoreStandInWarnings(FAutomationTestBase& Test)
	{
		Test.AddExpectedMessage(TEXT("not built yet"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1, false);
	}

	/** Sets a console variable for the scope of a test. */
	struct FScopedCVar
	{
		FScopedCVar(const TCHAR* Name, int32 Value) : Variable(IConsoleManager::Get().FindConsoleVariable(Name))
		{
			if (Variable != nullptr)
			{
				Old = Variable->GetInt();
				Variable->Set(Value, ECVF_SetByCode);
			}
		}
		~FScopedCVar()
		{
			if (Variable != nullptr)
			{
				Variable->Set(Old, ECVF_SetByCode);
			}
		}
		FScopedCVar(const FScopedCVar&) = delete;
		FScopedCVar& operator=(const FScopedCVar&) = delete;

		IConsoleVariable* Variable = nullptr;
		int32 Old = 0;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
