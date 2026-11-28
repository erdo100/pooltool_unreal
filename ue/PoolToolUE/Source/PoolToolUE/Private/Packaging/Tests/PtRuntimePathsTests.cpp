// Owner: C10 (packaging). The paths of the server's runtime: checkout defaults, the bundled
// layout through -PtRuntime, the -PtPython override, and the limits of CONTRACT.md 2.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Packaging/PtRuntimePaths.h"

namespace PtRuntimePathsTestDetail
{
	/** Adds arguments to the process command line for one scope (the paths read it on every call). */
	class FScopedCommandLine
	{
	public:
		explicit FScopedCommandLine(const FString& Extra)
			: Saved(FCommandLine::Get())
		{
			FCommandLine::Set(*(Saved + TEXT(" ") + Extra));
		}
		~FScopedCommandLine() { FCommandLine::Set(*Saved); }

	private:
		FString Saved;
	};

	/** <temp>/PtRuntimeTest_<guid>/{python/python.exe, app/}, deleted at the end of the scope. */
	class FFakeRuntime
	{
	public:
		FFakeRuntime()
			: Root(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation/PtRuntimeTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits))))
		{
			FFileHelper::SaveStringToFile(TEXT("not a real interpreter"), *FPaths::Combine(Root, TEXT("python/python.exe")));
			IFileManager::Get().MakeDirectory(*FPaths::Combine(Root, TEXT("app")), true);
		}
		~FFakeRuntime() { IFileManager::Get().DeleteDirectory(*Root, false, true); }

		FString Root;
	};

	FString Slashes(FString Path)
	{
		return Path.Replace(TEXT("\\"), TEXT("/"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtRuntimePathsCheckoutTest, "PoolToolUE.Packaging.Paths.Checkout", PtTestFlags)

bool FPtRuntimePathsCheckoutTest::RunTest(const FString& Parameters)
{
	using namespace PtRuntimePathsTestDetail;
	TestFalse(TEXT("an automation run is not a packaged game"), PtRuntimePaths::IsPackaged());
	TestTrue(TEXT("no runtime without -PtRuntime"), PtRuntimePaths::RuntimeRoot().IsEmpty());
	TestFalse(TEXT("no bundled runtime in a checkout"), PtRuntimePaths::HasBundledRuntime());
	TestTrue(TEXT("no bundled python"), PtRuntimePaths::BundledPython().IsEmpty());

	const FString Python = Slashes(PtRuntimePaths::PythonExecutable());
	TestTrue(TEXT("python is the repository's .venv"), Python.EndsWith(TEXT("/.venv/Scripts/python.exe")));
	const FString WorkingDirectory = Slashes(PtRuntimePaths::ServerWorkingDirectory());
	TestTrue(TEXT("the server runs in the repository root"), Python.StartsWith(WorkingDirectory));

	const TMap<FString, FString> Environment = PtRuntimePaths::ServerEnvironment();
	TestEqual(TEXT("user site packages off"), Environment.FindRef(TEXT("PYTHONNOUSERSITE")), FString(TEXT("1")));
	TestEqual(TEXT("PYTHONPATH is the repository root"), Environment.FindRef(TEXT("PYTHONPATH")), PtRuntimePaths::ServerWorkingDirectory());
	TestTrue(TEXT("the log goes to the project's log folder"), Slashes(PtRuntimePaths::ServerLogFile()).EndsWith(TEXT("/Logs/ptserver.log")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtRuntimePathsBundleTest, "PoolToolUE.Packaging.Paths.Bundle", PtTestFlags)

bool FPtRuntimePathsBundleTest::RunTest(const FString& Parameters)
{
	using namespace PtRuntimePathsTestDetail;
	FFakeRuntime Runtime;
	{
		FScopedCommandLine Scope(TEXT("-PtRuntime=\"") + Runtime.Root + TEXT("\""));
		TestEqual(TEXT("runtime root"), Slashes(PtRuntimePaths::RuntimeRoot()), Slashes(Runtime.Root));
		TestTrue(TEXT("bundle found"), PtRuntimePaths::HasBundledRuntime());
		TestEqual(TEXT("python from the bundle"), Slashes(PtRuntimePaths::PythonExecutable()), Slashes(Runtime.Root) + TEXT("/python/python.exe"));
		TestEqual(TEXT("working directory is app/"), Slashes(PtRuntimePaths::ServerWorkingDirectory()), Slashes(Runtime.Root) + TEXT("/app"));
		const TMap<FString, FString> Environment = PtRuntimePaths::ServerEnvironment();
		TestEqual(TEXT("user site packages off"), Environment.FindRef(TEXT("PYTHONNOUSERSITE")), FString(TEXT("1")));
		TestFalse(TEXT("no PYTHONPATH for the bundled interpreter (its ._pth file decides)"), Environment.Contains(TEXT("PYTHONPATH")));
	}
	{
		// -PtPython still wins; then the interpreter needs PYTHONPATH to find ptserver in app/.
		FScopedCommandLine Scope(TEXT("-PtRuntime=\"") + Runtime.Root + TEXT("\" -PtPython=\"X:/elsewhere/python.exe\""));
		TestEqual(TEXT("override wins"), PtRuntimePaths::PythonExecutable(), FString(TEXT("X:/elsewhere/python.exe")));
		TestEqual(TEXT("override gets PYTHONPATH = app/"), Slashes(PtRuntimePaths::ServerEnvironment().FindRef(TEXT("PYTHONPATH"))), Slashes(Runtime.Root) + TEXT("/app"));
	}
	{
		// A folder without python.exe is not a bundle: the checkout defaults apply.
		const FString Empty = FPaths::Combine(Runtime.Root, TEXT("app"));
		FScopedCommandLine Scope(TEXT("-PtRuntime=\"") + Empty + TEXT("\""));
		TestFalse(TEXT("no bundle without python.exe"), PtRuntimePaths::HasBundledRuntime());
		TestTrue(TEXT("falls back to the venv"), Slashes(PtRuntimePaths::PythonExecutable()).EndsWith(TEXT("/.venv/Scripts/python.exe")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtRuntimePathsLimitsTest, "PoolToolUE.Packaging.Paths.Limits", PtTestFlags)

bool FPtRuntimePathsLimitsTest::RunTest(const FString& Parameters)
{
	using namespace PtRuntimePathsTestDetail;
	const FString Numba = PtRuntimePaths::NumbaCacheDir();
	TestTrue(FString::Printf(TEXT("numba cache dir has at most 99 characters (%d: %s)"), Numba.Len(), *Numba), Numba.Len() <= 99);
	TestFalse(TEXT("numba cache dir is not empty"), Numba.IsEmpty());

	const FString Sessions = Slashes(PtRuntimePaths::SessionDir());
	TestTrue(TEXT("sessions live in the per-user data folder"), Sessions.StartsWith(Slashes(PtRuntimePaths::DataDir())));
	TestTrue(TEXT("the data folder is the contract's"), Slashes(PtRuntimePaths::DataDir()).EndsWith(TEXT("/pooltool_unreal")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
