// Owner: C10 (packaging).

#include "Packaging/PtRuntimePaths.h"

#include "Core/PtLaunch.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace
{
	/** numba adds up to about 155 characters below its cache folder; Windows paths stop at 259 (CONTRACT.md 2). */
	constexpr int32 MaxNumbaCacheDirLength = 99;

	FString Full(const FString& Path)
	{
		FString Result = FPaths::ConvertRelativePathToFull(Path);
		FPaths::NormalizeFilename(Result);
		return Result;
	}

	/** The path as the platform writes it (backslashes on Windows), for process arguments. */
	FString ForProcess(const FString& Path)
	{
		FString Result = Full(Path);
		FPaths::MakePlatformFilename(Result);
		return Result;
	}

	FString LocalAppData()
	{
		FString Dir = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
		if (Dir.IsEmpty())
		{
			Dir = FPlatformProcess::UserSettingsDir();
		}
		if (Dir.IsEmpty())
		{
			Dir = FPaths::ProjectSavedDir();
		}
		return Full(Dir);
	}

	bool UsesBundledPython()
	{
		return !PtLaunch::GetPythonOverride().IsSet() && PtRuntimePaths::HasBundledRuntime();
	}
}

namespace PtRuntimePaths
{
	bool IsPackaged()
	{
		return FPlatformProperties::RequiresCookedData();
	}

	FString DataDir()
	{
		return FPaths::Combine(LocalAppData(), TEXT("pooltool_unreal"));
	}

	FString RuntimeRoot()
	{
		FString Value;
		if (FParse::Value(FCommandLine::Get(), TEXT("-PtRuntime="), Value) && !Value.IsEmpty())
		{
			return Full(Value);
		}
		if (IsPackaged())
		{
			return Full(FPaths::Combine(FPaths::RootDir(), TEXT("PtRuntime")));
		}
		return FString();
	}

	FString BundledPython()
	{
		const FString Root = RuntimeRoot();
		return Root.IsEmpty() ? FString() : ForProcess(FPaths::Combine(Root, TEXT("python/python.exe")));
	}

	bool HasBundledRuntime()
	{
		const FString Root = RuntimeRoot();
		if (Root.IsEmpty())
		{
			return false;
		}
		IFileManager& Files = IFileManager::Get();
		return Files.FileExists(*FPaths::Combine(Root, TEXT("python/python.exe"))) &&
			Files.DirectoryExists(*FPaths::Combine(Root, TEXT("app")));
	}

	FString PythonExecutable()
	{
		if (const TOptional<FString> Override = PtLaunch::GetPythonOverride())
		{
			return Override.GetValue();
		}
		// A packaged game that lost its runtime still answers with the expected place, so C1's
		// error says where to look.
		if (HasBundledRuntime() || IsPackaged())
		{
			return BundledPython();
		}
		return FPaths::Combine(PtLaunch::GetRepositoryRoot(), TEXT(".venv/Scripts/python.exe"));
	}

	FString ServerWorkingDirectory()
	{
		if (HasBundledRuntime())
		{
			return ForProcess(FPaths::Combine(RuntimeRoot(), TEXT("app")));
		}
		return PtLaunch::GetRepositoryRoot();
	}

	TMap<FString, FString> ServerEnvironment()
	{
		TMap<FString, FString> Environment;
		Environment.Add(TEXT("PYTHONNOUSERSITE"), TEXT("1"));
		if (!UsesBundledPython())
		{
			// The bundled interpreter finds pooltool and ptserver through its python313._pth
			// (which also makes it ignore PYTHONPATH); any other interpreter needs the folder.
			Environment.Add(TEXT("PYTHONPATH"), ServerWorkingDirectory());
		}
		return Environment;
	}

	FString NumbaCacheDir()
	{
		FString Dir = FPaths::Combine(LocalAppData(), TEXT("pt/nc"));
		if (Dir.Len() > MaxNumbaCacheDirLength)
		{
			Dir = FPaths::Combine(Full(FPlatformProcess::UserTempDir()), TEXT("pt/nc"));
		}
		if (Dir.Len() > MaxNumbaCacheDirLength && Dir.Len() > 2)
		{
			Dir = Dir.Left(2) + TEXT("/pt/nc");  // the drive root
		}
		return Dir;
	}

	FString SessionDir()
	{
		return FPaths::Combine(DataDir(), TEXT("sessions"));
	}

	FString ServerLogFile()
	{
		if (IsPackaged())
		{
			// The install folder may be read-only (Program Files).
			return FPaths::Combine(DataDir(), TEXT("logs/ptserver.log"));
		}
		return Full(FPaths::Combine(FPaths::ProjectLogDir(), TEXT("ptserver.log")));
	}
}
