// Core tests (shared, owner: the integrator).

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtLaunch.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tickable.h"

namespace PtTest
{
	FString FixtureDir()
	{
		return PtLaunch::GetFixtureDir();
	}

	TArray<FString> GoldenShotNames()
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(FixtureDir() + TEXT("*.pttr")), true, false);
		TArray<FString> Names;
		for (const FString& File : Files)
		{
			Names.Add(FPaths::GetBaseFilename(File));
		}
		Names.Sort();
		return Names;
	}

	bool ReadText(const FString& Path, FString& Out)
	{
		return FFileHelper::LoadFileToString(Out, *Path);
	}

	bool ReadBytes(const FString& Path, TArray<uint8>& Out)
	{
		return FFileHelper::LoadFileToArray(Out, *Path);
	}

	TSharedPtr<FJsonValue> ParseJson(const FString& Text)
	{
		TSharedPtr<FJsonValue> Value;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Text), Value))
		{
			return nullptr;
		}
		return Value;
	}

	bool ReadProtocolSamples(TArray<TPair<FString, FString>>& Out)
	{
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *(FixtureDir() + TEXT("protocol/messages.txt"))))
		{
			return false;
		}
		for (const FString& Line : Lines)
		{
			FString Kind;
			FString Json;
			if (Line.Split(TEXT(" "), &Kind, &Json))
			{
				Out.Emplace(Kind, Json);
			}
		}
		return Out.Num() > 0;
	}

	void CompareJson(const TSharedPtr<FJsonValue>& Expected, const TSharedPtr<FJsonValue>& Actual, const FString& Path,
		const TArray<FString>& AllowedExtra, TArray<FString>& Problems)
	{
		if (!Expected.IsValid() || !Actual.IsValid() || Expected->Type != Actual->Type)
		{
			Problems.Add(Path + TEXT(": type differs or missing"));
			return;
		}
		switch (Expected->Type)
		{
		case EJson::Number:
			if (Expected->AsNumber() != Actual->AsNumber())
			{
				Problems.Add(FString::Printf(TEXT("%s: %.17g != %.17g"), *Path, Expected->AsNumber(), Actual->AsNumber()));
			}
			break;
		case EJson::String:
			if (Expected->AsString() != Actual->AsString())
			{
				Problems.Add(FString::Printf(TEXT("%s: '%s' != '%s'"), *Path, *Expected->AsString(), *Actual->AsString()));
			}
			break;
		case EJson::Boolean:
			if (Expected->AsBool() != Actual->AsBool())
			{
				Problems.Add(Path + TEXT(": boolean differs"));
			}
			break;
		case EJson::Array:
		{
			const TArray<TSharedPtr<FJsonValue>>& A = Expected->AsArray();
			const TArray<TSharedPtr<FJsonValue>>& B = Actual->AsArray();
			if (A.Num() != B.Num())
			{
				Problems.Add(FString::Printf(TEXT("%s: %d items != %d"), *Path, A.Num(), B.Num()));
				return;
			}
			for (int32 Index = 0; Index < A.Num(); ++Index)
			{
				CompareJson(A[Index], B[Index], FString::Printf(TEXT("%s[%d]"), *Path, Index), AllowedExtra, Problems);
			}
			break;
		}
		case EJson::Object:
		{
			const FJsonObject& A = *Expected->AsObject();
			const FJsonObject& B = *Actual->AsObject();
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : A.Values)
			{
				const FString Child = Path + TEXT(".") + Entry.Key;
				if (!B.HasField(Entry.Key))
				{
					Problems.Add(Child + TEXT(": dropped by C++"));
					continue;
				}
				CompareJson(Entry.Value, B.TryGetField(Entry.Key), Child, AllowedExtra, Problems);
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : B.Values)
			{
				const FString Child = Path + TEXT(".") + Entry.Key;
				if (!A.HasField(Entry.Key) && !AllowedExtra.Contains(Child))
				{
					Problems.Add(Child + TEXT(": added by C++"));
				}
			}
			break;
		}
		default:
			break;
		}
	}
}

FPtTestWorld::FPtTestWorld()
{
	World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("PtTestWorld"));
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	Context.SetCurrentWorld(World);
	World->AddToRoot();
}

FPtTestWorld::~FPtTestWorld()
{
	if (World != nullptr)
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		World->RemoveFromRoot();
		World = nullptr;
	}
}

void FPtTestWorld::Tick(float DeltaSeconds)
{
	if (World != nullptr)
	{
		// UWorld::Tick also ticks the world's tickable objects (UTickableWorldSubsystem);
		// PoolToolUE.Core.TestWorld checks that.
		World->Tick(LEVELTICK_All, DeltaSeconds);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
