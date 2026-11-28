// PoolToolCore: the binary image frame (CONTRACT.md 5).

#include "PoolToolCore/ImageFrame.h"

#include <cstring>
#include <string>
#include <utility>

#include "ByteIO.h"

namespace PoolToolCore
{
namespace
{

Result<ImageFrame> ImageFailure(std::string Message)
{
    Result<ImageFrame> Failed;
    Failed.Error = std::move(Message);
    return Failed;
}

} // namespace

Result<ImageFrame> ParseImageFrame(std::span<const std::uint8_t> Bytes)
{
    const std::size_t Size = Bytes.size();
    if (Size < ImageHeaderBytes)
    {
        return ImageFailure("image frame of " + std::to_string(Size) + " bytes has no header (" +
                       std::to_string(ImageHeaderBytes) + " bytes)");
    }
    const std::uint8_t* Data = Bytes.data();
    if (std::memcmp(Data, ImageMagic, sizeof(ImageMagic)) != 0)
    {
        return ImageFailure("not an image frame: magic '" +
                       Detail::Printable(std::string_view(reinterpret_cast<const char*>(Data), 4)) +
                       "', expected 'PTIM'");
    }
    const std::uint16_t Version = Detail::ReadU16(Data + 4);
    if (Version != ImageFormatVersion)
    {
        return ImageFailure("image format version " + std::to_string(Version) + " is not supported (expected " +
                       std::to_string(ImageFormatVersion) + ")");
    }
    ImageFrame Image;
    Image.Channels = Detail::ReadU16(Data + 6);
    Image.Width = Detail::ReadU32(Data + 8);
    Image.Height = Detail::ReadU32(Data + 12);
    Image.Index = Detail::ReadU32(Data + 16);
    if (Image.Channels != 1 && Image.Channels != 3)
    {
        return ImageFailure("image frame has " + std::to_string(Image.Channels) + " channels; it must have 1 or 3");
    }
    const std::uint64_t PixelBytes = std::uint64_t(Image.Width) * Image.Height * Image.Channels;
    if (Size - ImageHeaderBytes != PixelBytes)
    {
        return ImageFailure("image frame has " + std::to_string(Size) + " bytes, expected " +
                       std::to_string(ImageHeaderBytes) + " + " + std::to_string(PixelBytes) + " for " +
                       std::to_string(Image.Width) + " x " + std::to_string(Image.Height) + " x " +
                       std::to_string(Image.Channels));
    }
    Image.Pixels.assign(Data + ImageHeaderBytes, Data + Size);
    Result<ImageFrame> Parsed;
    Parsed.Value = std::move(Image);
    return Parsed;
}

Result<std::vector<std::uint8_t>> EncodeImageFrame(const ImageFrame& Image)
{
    Result<std::vector<std::uint8_t>> Encoded;
    if (Image.Channels != 1 && Image.Channels != 3)
    {
        Encoded.Error = "an image frame has 1 or 3 channels, got " + std::to_string(Image.Channels);
        return Encoded;
    }
    const std::uint64_t PixelBytes = std::uint64_t(Image.Width) * Image.Height * Image.Channels;
    if (Image.Pixels.size() != PixelBytes)
    {
        Encoded.Error = "image of " + std::to_string(Image.Width) + " x " + std::to_string(Image.Height) + " x " +
                        std::to_string(Image.Channels) + " needs " + std::to_string(PixelBytes) + " pixel bytes, got " +
                        std::to_string(Image.Pixels.size());
        return Encoded;
    }
    std::vector<std::uint8_t>& Out = Encoded.Value;
    Out.reserve(ImageHeaderBytes + Image.Pixels.size());
    Out.insert(Out.end(), std::begin(ImageMagic), std::end(ImageMagic));
    Detail::AppendU16(Out, ImageFormatVersion);
    Detail::AppendU16(Out, Image.Channels);
    Detail::AppendU32(Out, Image.Width);
    Detail::AppendU32(Out, Image.Height);
    Detail::AppendU32(Out, Image.Index);
    Out.insert(Out.end(), Image.Pixels.begin(), Image.Pixels.end());
    return Encoded;
}

std::vector<std::uint8_t> PackBgra8(const std::uint8_t* Bgra, std::uint32_t Width, std::uint32_t Height,
                                    std::uint32_t RowPitch, bool Gray)
{
    const std::size_t Channels = Gray ? 1 : 3;
    std::vector<std::uint8_t> Pixels;
    Pixels.reserve(std::size_t(Width) * Height * Channels);
    for (std::uint32_t Row = 0; Row < Height; ++Row)
    {
        const std::uint8_t* In = Bgra + std::size_t(Row) * RowPitch * 4;
        for (std::uint32_t Column = 0; Column < Width; ++Column, In += 4)
        {
            const std::uint8_t Blue = In[0], Green = In[1], Red = In[2];
            if (Gray)
            {
                Pixels.push_back(Luma(Red, Green, Blue));
            }
            else
            {
                Pixels.push_back(Red);
                Pixels.push_back(Green);
                Pixels.push_back(Blue);
            }
        }
    }
    return Pixels;
}

} // namespace PoolToolCore
