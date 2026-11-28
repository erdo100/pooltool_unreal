// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.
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
