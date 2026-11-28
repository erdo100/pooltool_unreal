// Core (shared, owner: the integrator). How this process was started: the command line
// options of CONTRACT.md 2 and the development paths. Frozen for wave C.
//
//   -PtMode=game|viewer|export     the mode (default game)
//   -PtServer=ws://127.0.0.1:<n>   connect there instead of starting a server
//   -PtPython=<python.exe>         the Python that runs ptserver (game mode, C1/C10)
//   -PtMock                        use FPtMockLink instead of a server (wave C, tests)
//   -PtFixtures=<dir>              the golden fixtures (default <repo>/ue/fixtures)

#pragma once

#include "CoreMinimal.h"

/** The three ways in (CONTRACT.md 2). */
enum class EPtMode : uint8
{
	Game,
	Viewer,
	Export,
};

namespace PtLaunch
{
	/** -PtMode, default Game. An unknown value is logged and read as Game. */
	POOLTOOLUE_API EPtMode GetMode();

	/** "game", "viewer" or "export" (the protocol's mode names). */
	POOLTOOLUE_API const TCHAR* ModeName(EPtMode Mode);

	/** The protocol's mode name to EPtMode; false if unknown. */
	POOLTOOLUE_API bool ParseMode(const FString& Name, EPtMode& OutMode);

	/** -PtServer, if given. */
	POOLTOOLUE_API TOptional<FString> GetServerUrl();

	/** -PtPython, if given. */
	POOLTOOLUE_API TOptional<FString> GetPythonOverride();

	/** -PtMock: use the mock link. */
	POOLTOOLUE_API bool UseMockLink();

	/**
	 * The repository root in a development checkout (two levels above the project:
	 * <repo>/ue/PoolToolUE), absolute, with a trailing slash. In a packaged game this
	 * folder does not exist; see PtRuntimePaths (C10) for what is shipped.
	 */
	POOLTOOLUE_API FString GetRepositoryRoot();

	/** -PtFixtures, else the environment variable POOLTOOL_UE_FIXTURES, else <repo>/ue/fixtures/. */
	POOLTOOLUE_API FString GetFixtureDir();
}
