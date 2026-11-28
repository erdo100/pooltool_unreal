// Core (shared, owner: the integrator).

#include "Core/PtLaunch.h"

#include "Core/PtLog.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"

namespace PtLaunch
{
	const TCHAR* ModeName(EPtMode Mode)
	{
		switch (Mode)
		{
		case EPtMode::Viewer:
			return TEXT("viewer");
		case EPtMode::Export:
			return TEXT("export");
		default:
			return TEXT("game");
		}
	}

	bool ParseMode(const FString& Name, EPtMode& OutMode)
	{
		for (const EPtMode Mode : {EPtMode::Game, EPtMode::Viewer, EPtMode::Export})
		{
			if (Name.Equals(ModeName(Mode), ESearchCase::IgnoreCase))
			{
				OutMode = Mode;
				return true;
			}
		}
		return false;
	}

	EPtMode GetMode()
	{
		FString Value;
		EPtMode Mode = EPtMode::Game;
		if (FParse::Value(FCommandLine::Get(), TEXT("-PtMode="), Value) && !ParseMode(Value, Mode))
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[Core] unknown -PtMode=%s, using game"), *Value);
		}
		return Mode;
	}

	TOptional<FString> GetServerUrl()
	{
		FString Value;
		if (FParse::Value(FCommandLine::Get(), TEXT("-PtServer="), Value) && !Value.IsEmpty())
		{
			return Value;
		}
		return {};
	}

	TOptional<FString> GetPythonOverride()
	{
		FString Value;
		if (FParse::Value(FCommandLine::Get(), TEXT("-PtPython="), Value) && !Value.IsEmpty())
		{
			return Value;
		}
		return {};
	}

	bool UseMockLink()
	{
		return FParse::Param(FCommandLine::Get(), TEXT("PtMock"));
	}

	FString GetRepositoryRoot()
	{
		FString Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../..")));
		FPaths::NormalizeDirectoryName(Root);
		return Root + TEXT("/");
	}

	FString GetFixtureDir()
	{
		FString Dir;
		if (!FParse::Value(FCommandLine::Get(), TEXT("-PtFixtures="), Dir) || Dir.IsEmpty())
		{
			Dir = FPlatformMisc::GetEnvironmentVariable(TEXT("POOLTOOL_UE_FIXTURES"));
		}
		if (Dir.IsEmpty())
		{
			Dir = FPaths::Combine(GetRepositoryRoot(), TEXT("ue/fixtures"));
		}
		Dir = FPaths::ConvertRelativePathToFull(Dir);
		FPaths::NormalizeDirectoryName(Dir);
		return Dir + TEXT("/");
	}
}
