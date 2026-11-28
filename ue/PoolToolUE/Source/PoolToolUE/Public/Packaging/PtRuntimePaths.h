// Owner: C10 (packaging). The API B1 declared is frozen (C1 calls it); C10 added RuntimeRoot,
// HasBundledRuntime, BundledPython and DataDir.
//
// Where the game finds what it needs to run ptserver. In a development checkout these
// are the repository's .venv and sources; in a packaged game, what ue\tools\package.ps1
// puts next to the executable: the folder PtRuntime (ue/packaging/make_runtime.py)
//
//   <root>/PtRuntime/python/python.exe   interpreter, standard library, site-packages
//   <root>/PtRuntime/app/                pooltool and ptserver (on sys.path through python313._pth)
//   <root>/PtRuntime/tools/              pt_runtime_tool.py (check, numba cache warm-up)
//
// where <root> is FPaths::RootDir() (the folder with the launcher PoolToolUE.exe). Command
// line: -PtPython=<python.exe> overrides the interpreter, -PtRuntime=<dir> names another
// PtRuntime folder (a checkout can run the bundle from ue/packaging/runtime that way).

#pragma once

#include "CoreMinimal.h"

namespace PtRuntimePaths
{
	/** Whether this is a packaged game (no repository around it). */
	POOLTOOLUE_API bool IsPackaged();

	/** python.exe that runs ptserver: -PtPython, else the bundled one, else <repo>/.venv/Scripts/python.exe. */
	POOLTOOLUE_API FString PythonExecutable();

	/** Working directory of the server process (where `python -m ptserver` finds the ptserver package). */
	POOLTOOLUE_API FString ServerWorkingDirectory();

	/** Extra environment for the server process, e.g. PYTHONPATH, PYTHONNOUSERSITE=1. */
	POOLTOOLUE_API TMap<FString, FString> ServerEnvironment();

	/** --numba-cache-dir: writable, at most 99 characters (CONTRACT.md 2). */
	POOLTOOLUE_API FString NumbaCacheDir();

	/** --session-dir: the saved games. */
	POOLTOOLUE_API FString SessionDir();

	/** --log-file of the server. */
	POOLTOOLUE_API FString ServerLogFile();

	// ---- added by C10 ----

	/**
	 * The folder of the bundled runtime: -PtRuntime, else <RootDir>/PtRuntime in a packaged
	 * game; empty in a checkout without -PtRuntime. In a packaged game it is returned even if
	 * it does not exist, so that an error can name the place that was expected.
	 */
	POOLTOOLUE_API FString RuntimeRoot();

	/** Whether RuntimeRoot() holds python/python.exe and app/. */
	POOLTOOLUE_API bool HasBundledRuntime();

	/** <RuntimeRoot>/python/python.exe (empty without a RuntimeRoot). */
	POOLTOOLUE_API FString BundledPython();

	/** Writable per-user folder of the game's data: %LOCALAPPDATA%/pooltool_unreal. */
	POOLTOOLUE_API FString DataDir();
}
