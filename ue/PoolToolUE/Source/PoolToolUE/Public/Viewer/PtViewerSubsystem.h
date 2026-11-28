// Owner: C13 (viewer mode). B1 wrote this stub; the public API below is frozen for wave C.
// In viewer mode (-PtMode=viewer) C13 binds IPtLink::OnShowRequest when the world begins
// play, shows the shots (table and balls from the shot headers, C3; playback, C2;
// camera, C5), keeps a shot list with next and previous and pooltool's parallel mode,
// and answers AnswerShow when the user presses Esc. Unreal quits when the link closes.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtViewerSubsystem.generated.h"

UCLASS()
class POOLTOOLUE_API UPtViewerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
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

private:
	int64 RequestId = 0;
	TArray<FPtShotData> Shots;
	int32 Current = 0;
	bool bOpen = false;
	bool bParallel = false;
};
