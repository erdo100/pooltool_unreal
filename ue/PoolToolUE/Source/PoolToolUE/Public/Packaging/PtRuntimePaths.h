// Owner: C10 (packaging). B1 wrote this stub; the API is frozen for wave C (C1 calls it).
//
// Where the game finds what it needs to run ptserver. In a development checkout these
// are the repository's .venv and sources; in a packaged game, what C10 bundles next to
// the executable (a Python runtime with pooltool and ptserver).

#pragma once

#include "CoreMinimal.h"

namespace PtRuntimePaths
{
	/** Whether this is a packaged game (no repository around it). */
	POOLTOOLUE_API bool IsPackaged();

	/** python.exe that runs ptserver: -PtPython, else the bundled one (packaged), else <repo>/.venv/Scripts/python.exe. */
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
}
