// Owner: C10 (packaging). Stub by B1: development defaults only.

#include "Packaging/PtRuntimePaths.h"

#include "Core/PtLaunch.h"
#include "HAL/PlatformMisc.h"
#include "Misc/App.h"
#include "Misc/Paths.h"

namespace PtRuntimePaths
{
	bool IsPackaged()
	{
		return FPlatformProperties::RequiresCookedData();
	}

	FString PythonExecutable()
	{
		if (const TOptional<FString> Override = PtLaunch::GetPythonOverride())
		{
			return Override.GetValue();
		}
		return FPaths::Combine(PtLaunch::GetRepositoryRoot(), TEXT(".venv/Scripts/python.exe"));
	}

	FString ServerWorkingDirectory()
	{
		return PtLaunch::GetRepositoryRoot();
	}

	TMap<FString, FString> ServerEnvironment()
	{
		TMap<FString, FString> Environment;
		Environment.Add(TEXT("PYTHONNOUSERSITE"), TEXT("1"));
		Environment.Add(TEXT("PYTHONPATH"), PtLaunch::GetRepositoryRoot());
		return Environment;
	}

	FString NumbaCacheDir()
	{
		return FPaths::Combine(FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA")), TEXT("pt/nc"));
	}

	FString SessionDir()
	{
		return FPaths::Combine(FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA")), TEXT("pooltool_unreal/sessions"));
	}

	FString ServerLogFile()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectLogDir(), TEXT("ptserver.log")));
	}
}
