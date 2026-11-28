// Owner: C14 (frame export). B1 wrote this stub; the public API below is frozen for wave C.
// In export mode (-PtMode=export) C14 binds IPtLink::OnRenderFramesRequest when the world
// begins play, builds the scene (C3), steps the player (C2, SetAutoAdvance(false), Seek),
// renders offscreen at the requested size (scene capture or the viewport with
// -RenderOffscreen), reads the pixels back, encodes them with PtImageFrame::Encode and
// answers in parts with AnswerRenderFrames: N = PtProtocol::ExpectedFrameCount(t_end, fps)
// frames, indices from 0 without gaps. Needs the GPU: take the gpu lock to run it.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtExportSubsystem.generated.h"

UCLASS()
class POOLTOOLUE_API UPtExportSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Render the frames of a render_frames request with id RequestId and answer through the link. */
	void RenderFrames(int64 RequestId, const FPtRenderFrames& Request, const FPtShotData& Shot);

	/** A request is being rendered. */
	bool IsBusy() const;

private:
	bool bBusy = false;
};
