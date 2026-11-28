// PoolToolCore: the binary image frame of frame export (ue_port/CONTRACT.md, section 5).
//
// Little-endian:
//
//   header  20 bytes   char[4] "PTIM", uint16 version (1), uint16 channels (1 or 3),
//                      uint32 width, uint32 height, uint32 frame index
//   pixels  height x width x channels uint8, top row first, RGB order
//
// The reference implementation is ptserver/frames.py (encode_image, decode_image).

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "PoolToolCore/Result.h"

namespace PoolToolCore
{

inline constexpr char ImageMagic[4] = {'P', 'T', 'I', 'M'};
inline constexpr std::uint16_t ImageFormatVersion = 1;
inline constexpr std::size_t ImageHeaderBytes = 20;

struct ImageFrame
{
    std::uint16_t Channels = 3;
    std::uint32_t Width = 0;
    std::uint32_t Height = 0;
    std::uint32_t Index = 0;
    /** Height x Width x Channels bytes, top row first, RGB order. */
    std::vector<std::uint8_t> Pixels;
};

/** Decode an image frame: magic, version 1, 1 or 3 channels, and exactly the pixel bytes the size says. */
Result<ImageFrame> ParseImageFrame(std::span<const std::uint8_t> Bytes);

/** Encode an image frame; Pixels must hold Width x Height x Channels bytes. */
Result<std::vector<std::uint8_t>> EncodeImageFrame(const ImageFrame& Image);

/**
 * Pixels as Unreal reads them back (FColor: B, G, R, A per pixel, top row first, rows
 * RowPitch pixels apart) packed into a frame's pixel layout: RGB, or with Gray one
 * channel of luma computed exactly as pooltool's rgb2gray does (Pillow's "L"
 * conversion: (19595 R + 38470 G + 7471 B + 32768) >> 16). Alpha is dropped.
 */
std::vector<std::uint8_t> PackBgra8(const std::uint8_t* Bgra, std::uint32_t Width, std::uint32_t Height,
                                    std::uint32_t RowPitch, bool Gray);

/** pooltool's (Pillow's) luma of one RGB pixel. */
constexpr std::uint8_t Luma(std::uint8_t Red, std::uint8_t Green, std::uint8_t Blue) noexcept
{
    return static_cast<std::uint8_t>((19595u * Red + 38470u * Green + 7471u * Blue + 0x8000u) >> 16);
}

} // namespace PoolToolCore
