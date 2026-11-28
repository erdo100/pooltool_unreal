// DRAFT (wave A, package A4): not compiled against Unreal, not tested in Unreal.
// Checked only against the stand-in headers in ue/drafts/syntax_check (see README.md).
//
// The binary image frame of frame export (CONTRACT.md 5) for C14: pixels read back from
// a render target (FColor, B G R A) become one binary WebSocket message of a `frames`
// answer. The packing and the gray conversion (exactly pooltool's rgb2gray) are
// PoolToolCore's (tested there against Pillow).

#pragma once

#include "CoreMinimal.h"

namespace PtImageFrame
{
	/**
	 * Encode Width x Height pixels (top row first, as ReadPixels returns them) as image
	 * frame FrameIndex: RGB, or with bGray one luma channel. False with OutError if the
	 * pixel count does not match.
	 */
	POOLTOOLUE_API bool Encode(TConstArrayView<FColor> Pixels, int32 Width, int32 Height, int32 FrameIndex, bool bGray,
		TArray<uint8>& OutBytes, FString& OutError);
}
