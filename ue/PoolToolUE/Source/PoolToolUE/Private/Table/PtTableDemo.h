// Owner: C3 (tables and balls). The demo scene of -PtDemo=Table (WAVE_C.md section 7) and
// the mock's canned tables and states it is built from.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"

class UPtTableSubsystem;
class UWorld;

namespace PtTableDemo
{
	/** The mock's welcome (every table's geometry) and canned states by game type. */
	struct FMockGame
	{
		FPtWelcome Welcome;
		TMap<FString, FPtState> States;
	};

	/** Read <fixtures>/protocol/mock_game.json. */
	bool LoadMockGame(FMockGame& Out, FString& OutError);

	/** A camera position and target for a named view of a table (see PtTableSubsystem.h). */
	bool ViewFor(const FString& View, const FBox& TableBounds, double FloorZ, FVector& OutLocation, FVector& OutTarget, double& OutFov);

	/** Build the demo: table, balls, camera; logs "[Table] demo ready". */
	void Run(UWorld& World, UPtTableSubsystem& Tables);
}
