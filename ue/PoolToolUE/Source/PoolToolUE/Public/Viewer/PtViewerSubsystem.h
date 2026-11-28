// Owner: C13 (viewer mode). B1 wrote the stub; the public API marked frozen is called by
// others and keeps its meaning. C13 added the members below it.
//
// In viewer mode (-PtMode=viewer) the subsystem binds IPtLink::OnShowRequest when the world
// begins play, shows the shots (table and balls from the shot headers, C3; playback, C2;
// camera, C5), keeps a shot list with next and previous and pooltool's parallel mode,
// and answers AnswerShow when the user presses Esc. Unreal quits when the link closes
// (that is C1's).
//
// One shot at a time: the table and the balls (group 0) of the current shot play from t = 0.
// Parallel mode: the table of the first shot, one ball group per shot, every trajectory at
// once (UPtPlaybackSubsystem::PlayMany). In parallel mode next and previous only move the
// index (nothing is marked in the list); it is the shot shown when parallel mode ends.
//
// Input comes from UPtInputSubsystem's events (C8): next and previous shot, pause, rewind,
// faster, slower, cancel (closes). Console commands pt.viewer.next / .previous / .parallel /
// .close do the same without C8.
//
// Demo: -PtMock -PtMode=viewer -PtDemo=Viewer builds the scene from the mock's golden shots
// and logs "[Viewer] demo ready". Options of the demo: -PtViewerAt=<seconds> seeks and
// pauses there, -PtViewerShot=<n> starts at shot n (1 based), -PtViewerParallel starts in
// parallel mode.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtViewerSubsystem.generated.h"

class UPtViewerWidget;

UCLASS()
class POOLTOOLUE_API UPtViewerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// -- Frozen API ----------------------------------------------------------------------

	/** Show these shots (from a show request with id RequestId; 0 for none to answer). */
	void ShowShots(int64 RequestId, const FPtShow& Show, const TArray<FPtShotData>& Shots);

	/** Close the viewer and answer the request (ack). */
	void Close();

	bool IsOpen() const;
	int32 GetCurrentShot() const;
	int32 GetNumShots() const;
	void NextShot();
	void PreviousShot();

	/** pooltool's parallel mode: every shot at once. */
	void SetParallel(bool bParallel);
	bool IsParallel() const;

	// -- C13 additions -------------------------------------------------------------------

	/** Bind OnShowRequest of this link (done by OnWorldBeginPlay in viewer mode; tests call it with a mock). */
	void BindToLink(const TSharedRef<IPtLink>& Link);

	/** Bind the viewer events of UPtInputSubsystem (done by OnWorldBeginPlay in viewer mode). */
	void BindToInput();

	/** The title of the show. */
	const FString& GetTitle() const { return Title; }

	/** One line for the list: number, duration, events. Empty for an index out of range. */
	FString GetShotLabel(int32 Index) const;

	/** The same line from a header (also for tests). */
	static FString MakeShotLabel(int32 Index, const FPtShotHeader& Header);

	/** Playback speed set by faster and slower (1 is real time). */
	double GetSpeed() const { return Speed; }

	/** Toggle pause, rewind (and play on), faster and slower: what the input events do. */
	void TogglePause();
	void RewindShot();
	void Faster();
	void Slower();

	/** Added in wave D: parallel mode on or off (C8's OnToggleParallel, Enter). */
	void ToggleParallel();
	/** Added in wave D: step the playback by PlaybackSeconds (C8's OnScrub, the arrow keys). */
	void Scrub(double PlaybackSeconds);

	/** How often the scene was built (tests). */
	int32 GetSceneBuilds() const { return SceneBuilds; }

	/** The widget with the title and the list, null without a player (tests, no UI). */
	UPtViewerWidget* GetWidget() const { return Widget; }

	// USubsystem, UWorldSubsystem
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	bool CheckShots(const TArray<FPtShotData>& InShots, FString& OutError) const;
	void BuildScene();
	void ApplyShowCamera();
	void SetSpeedClamped(double NewSpeed);
	void EnsureWidget();
	void RefreshWidget();
	void RemoveWidget();
	void Answer(int64 Id);
	void HandleShowRequest(int64 Id, const FPtShow& Show, const TArray<FPtShotData>& InShots);
	void ApplyDemoOptions();

	int64 RequestId = 0;
	TArray<FPtShotData> Shots;
	int32 Current = 0;
	bool bOpen = false;
	bool bParallel = false;

	FString Title;
	TOptional<FPtCamera> ShowCamera;
	double Speed = 1.0;
	int32 SceneBuilds = 0;
	FString TableKey;

	TWeakPtr<IPtLink> BoundLink;
	FDelegateHandle ShowHandle;
	bool bInputBound = false;

	/** -PtDemo=Viewer: log "[Viewer] demo ready" once the first show is on screen. */
	bool bDemo = false;
	bool bDemoReported = false;

	UPROPERTY()
	TObjectPtr<UPtViewerWidget> Widget;
};
