// Core tests (shared, owner: the integrator). Helpers for every package's automation tests.
//
// A package puts its tests in Private/<Area>/Tests/ and names them
// "PoolToolUE.<Area>.<Test>", so `ue\tools\run_tests.ps1 -Filter PoolToolUE.<Area>` runs
// only its own. Use PtTestFlags so the tests run in the headless editor of
// run_tests.ps1. Tests must not need a GPU, a window, the Python server or assets under
// Content/ (a fresh worktree has none): use FPtMockLink, FPtTestWorld and the fixtures.

#pragma once

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonValue.h"

class UWorld;

/** Flags for the module's tests: the headless editor of run_tests.ps1, and a game build. */
inline constexpr EAutomationTestFlags PtTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter;

namespace PtTest
{
	/** PtLaunch::GetFixtureDir(): <repo>/ue/fixtures/ in a checkout. */
	FString FixtureDir();

	/** Names of the golden shots (<name>.pttr in the fixture folder), sorted. */
	TArray<FString> GoldenShotNames();

	bool ReadText(const FString& Path, FString& Out);
	bool ReadBytes(const FString& Path, TArray<uint8>& Out);

	/** Any JSON value, or null if Text is not JSON. */
	TSharedPtr<FJsonValue> ParseJson(const FString& Text);

	/** The lines "<kind> <JSON>" of fixtures/protocol/messages.txt. */
	bool ReadProtocolSamples(TArray<TPair<FString, FString>>& Out);

	/**
	 * Compare two JSON trees exactly (numbers bit for bit). Problems get one line each
	 * with the path; AllowedExtra lists paths ("new_game.cue_collision") that Actual may
	 * add.
	 */
	void CompareJson(const TSharedPtr<FJsonValue>& Expected, const TSharedPtr<FJsonValue>& Actual, const FString& Path,
		const TArray<FString>& AllowedExtra, TArray<FString>& Problems);
}

/**
 * A game world for a test, with its world subsystems, torn down at the end of the scope:
 *
 *   FPtTestWorld TestWorld;
 *   UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
 *
 * No game instance (so no UPtLinkSubsystem): pass a FPtMockLink where a link is needed.
 * Nothing ticks unless the test calls TestWorld.Tick(DeltaSeconds).
 */
class FPtTestWorld
{
public:
	FPtTestWorld();
	~FPtTestWorld();
	FPtTestWorld(const FPtTestWorld&) = delete;
	FPtTestWorld& operator=(const FPtTestWorld&) = delete;

	UWorld* Get() const { return World; }

	/** Tick the world (and its tickable subsystems) once. */
	void Tick(float DeltaSeconds);

private:
	UWorld* World = nullptr;
};

#endif // WITH_DEV_AUTOMATION_TESTS
