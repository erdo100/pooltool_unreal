// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.

#include "Core/PtImageFrame.h"

#include "PoolToolCore/ImageFrame.h"

namespace PtImageFrame
{
	bool Encode(TConstArrayView<FColor> Pixels, int32 Width, int32 Height, int32 FrameIndex, bool bGray,
		TArray<uint8>& OutBytes, FString& OutError)
	{
		OutBytes.Reset();
		if (Width <= 0 || Height <= 0 || FrameIndex < 0 || static_cast<int64>(Width) * Height != Pixels.Num())
		{
			OutError = FString::Printf(TEXT("image of %d x %d (frame %d) cannot come from %d pixels"), Width, Height,
				FrameIndex, Pixels.Num());
			return false;
		}
		// FColor is B, G, R, A in memory on every platform Unreal supports (little-endian).
		static_assert(sizeof(FColor) == 4, "FColor must be four bytes");
		PoolToolCore::ImageFrame Image;
		Image.Width = static_cast<std::uint32_t>(Width);
		Image.Height = static_cast<std::uint32_t>(Height);
		Image.Channels = bGray ? 1 : 3;
		Image.Index = static_cast<std::uint32_t>(FrameIndex);
		Image.Pixels = PoolToolCore::PackBgra8(reinterpret_cast<const std::uint8_t*>(Pixels.GetData()), Image.Width,
			Image.Height, Image.Width, bGray);
		const PoolToolCore::Result<std::vector<std::uint8_t>> Encoded = PoolToolCore::EncodeImageFrame(Image);
		if (!Encoded.Ok())
		{
			OutError = UTF8_TO_TCHAR(Encoded.Error.c_str());
			return false;
		}
		OutBytes.SetNumUninitialized(static_cast<int32>(Encoded.Value.size()));
		FMemory::Memcpy(OutBytes.GetData(), Encoded.Value.data(), Encoded.Value.size());
		return true;
	}
}
