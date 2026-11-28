// Tests of ImageFrame.h: the image frame codec and the BGRA packing for frame export.

#include <cstring>
#include <vector>

#include "MiniTest.h"
#include "PoolToolCore/ImageFrame.h"

using namespace PoolToolCore;

namespace
{

using Bytes = std::vector<std::uint8_t>;

ImageFrame Gradient(std::uint32_t Width, std::uint32_t Height, std::uint16_t Channels, std::uint32_t Index)
{
    ImageFrame Image;
    Image.Width = Width;
    Image.Height = Height;
    Image.Channels = Channels;
    Image.Index = Index;
    for (std::size_t Each = 0; Each < std::size_t(Width) * Height * Channels; ++Each)
    {
        Image.Pixels.push_back(static_cast<std::uint8_t>(Each * 7));
    }
    return Image;
}

} // namespace

PT_TEST(ImageRoundTrip)
{
    for (const std::uint16_t Channels : {std::uint16_t{1}, std::uint16_t{3}})
    {
        const ImageFrame Image = Gradient(4, 3, Channels, 9);
        const Result<Bytes> Encoded = EncodeImageFrame(Image);
        PT_REQUIRE(Encoded.Ok());
        PT_EXPECT(Encoded.Value.size() == ImageHeaderBytes + 12u * Channels);
        PT_EXPECT(std::memcmp(Encoded.Value.data(), "PTIM\x01\x00", 6) == 0);
        const Result<ImageFrame> Parsed = ParseImageFrame(Encoded.Value);
        PT_REQUIRE(Parsed.Ok());
        PT_EXPECT(Parsed.Value.Width == 4 && Parsed.Value.Height == 3);
        PT_EXPECT(Parsed.Value.Channels == Channels && Parsed.Value.Index == 9);
        PT_EXPECT(Parsed.Value.Pixels == Image.Pixels);
    }
}

PT_TEST(ImageRejections)
{
    const Bytes Data = EncodeImageFrame(Gradient(4, 3, 3, 0)).Value;
    PT_EXPECT_CONTAINS(ParseImageFrame(Bytes(Data.begin(), Data.begin() + 19)).Error, "of 19 bytes has no header");
    Bytes Foreign = Data;
    std::memcpy(Foreign.data(), "PTTR", 4);
    PT_EXPECT_CONTAINS(ParseImageFrame(Foreign).Error, "not an image frame: magic 'PTTR'");
    Bytes Version = Data;
    Version[4] = 7;
    PT_EXPECT_CONTAINS(ParseImageFrame(Version).Error, "image format version 7 is not supported");
    Bytes Channels = Data;
    Channels[6] = 2;
    PT_EXPECT_CONTAINS(ParseImageFrame(Channels).Error, "has 2 channels; it must have 1 or 3");
    PT_EXPECT_CONTAINS(ParseImageFrame(Bytes(Data.begin(), Data.end() - 1)).Error,
                       "image frame has 55 bytes, expected 20 + 36 for 4 x 3 x 3");
    Bytes Long = Data;
    Long.push_back(1);
    PT_EXPECT(!ParseImageFrame(Long).Ok());

    ImageFrame Wrong = Gradient(4, 3, 3, 0);
    Wrong.Pixels.pop_back();
    PT_EXPECT_CONTAINS(EncodeImageFrame(Wrong).Error, "needs 36 pixel bytes, got 35");
    Wrong.Channels = 4;
    PT_EXPECT_CONTAINS(EncodeImageFrame(Wrong).Error, "1 or 3 channels, got 4");
}

PT_TEST(PackBgraToRgbAndGray)
{
    // Two rows of two pixels, stored with a row pitch of three pixels (padding in between).
    const std::uint8_t Bgra[] = {
        1,   2,   3,   255, 10,  20,  30,  255, 99, 99, 99, 99, // row 0 and one pixel of padding
        0,   0,   0,   0,   255, 255, 255, 255, 99, 99, 99, 99, // row 1 and one pixel of padding
    };
    const Bytes Rgb = PackBgra8(Bgra, 2, 2, 3, false);
    PT_EXPECT((Rgb == Bytes{3, 2, 1, 30, 20, 10, 0, 0, 0, 255, 255, 255}));
    const Bytes Gray = PackBgra8(Bgra, 2, 2, 3, true);
    PT_REQUIRE(Gray.size() == 4);
    PT_EXPECT(Gray[0] == Luma(3, 2, 1));
    PT_EXPECT(Gray[1] == Luma(30, 20, 10));
    PT_EXPECT(Gray[2] == 0 && Gray[3] == 255);
}

PT_TEST(LumaIsPillows)
{
    // Pillow's "L": (19595 R + 38470 G + 7471 B + 0x8000) >> 16, as pooltool's rgb2gray.
    PT_EXPECT(Luma(0, 0, 0) == 0);
    PT_EXPECT(Luma(255, 255, 255) == 255);
    PT_EXPECT(Luma(255, 0, 0) == 76);
    PT_EXPECT(Luma(0, 255, 0) == 150);
    PT_EXPECT(Luma(0, 0, 255) == 29);
}
