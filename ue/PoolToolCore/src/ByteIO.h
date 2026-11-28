// PoolToolCore, private: little-endian reads and writes, and small text helpers for
// error messages. Not part of the public headers.

#pragma once

#include <bit>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace PoolToolCore::Detail
{

inline std::uint16_t ReadU16(const std::uint8_t* Bytes) noexcept
{
    return static_cast<std::uint16_t>(Bytes[0] | (Bytes[1] << 8));
}

inline std::uint32_t ReadU32(const std::uint8_t* Bytes) noexcept
{
    return static_cast<std::uint32_t>(Bytes[0]) | (static_cast<std::uint32_t>(Bytes[1]) << 8) |
           (static_cast<std::uint32_t>(Bytes[2]) << 16) | (static_cast<std::uint32_t>(Bytes[3]) << 24);
}

inline float ReadF32(const std::uint8_t* Bytes) noexcept
{
    return std::bit_cast<float>(ReadU32(Bytes));
}

inline void AppendU16(std::vector<std::uint8_t>& Out, std::uint16_t Value)
{
    Out.push_back(static_cast<std::uint8_t>(Value & 0xFFu));
    Out.push_back(static_cast<std::uint8_t>(Value >> 8));
}

inline void AppendU32(std::vector<std::uint8_t>& Out, std::uint32_t Value)
{
    for (int Shift = 0; Shift < 32; Shift += 8)
    {
        Out.push_back(static_cast<std::uint8_t>((Value >> Shift) & 0xFFu));
    }
}

inline void AppendF32(std::vector<std::uint8_t>& Out, float Value)
{
    AppendU32(Out, std::bit_cast<std::uint32_t>(Value));
}

/** Shortest text that reads back as the same number (a float as a float: 0.005, not 0.00499999988). */
template <class Number>
std::string FormatNumber(Number Value)
{
    char Buffer[32];
    const std::to_chars_result Written = std::to_chars(Buffer, Buffer + sizeof(Buffer), Value);
    if (Written.ec != std::errc())
    {
        return "?";
    }
    return std::string(Buffer, Written.ptr);
}

/** Bytes as text for a message: printable ASCII as is, everything else as \xNN. */
inline std::string Printable(std::string_view Bytes)
{
    static constexpr char Hex[] = "0123456789abcdef";
    std::string Text;
    for (const char Character : Bytes)
    {
        const auto Code = static_cast<unsigned char>(Character);
        if (Code >= 0x20 && Code < 0x7F && Code != '\\' && Code != '\'')
        {
            Text.push_back(Character);
        }
        else
        {
            Text += "\\x";
            Text.push_back(Hex[Code >> 4]);
            Text.push_back(Hex[Code & 0xF]);
        }
    }
    return Text;
}

/** Whether Text is well-formed UTF-8 (no overlong forms, no surrogates, at most U+10FFFF). */
inline bool IsValidUtf8(std::string_view Text) noexcept
{
    std::size_t Index = 0;
    while (Index < Text.size())
    {
        const auto Lead = static_cast<unsigned char>(Text[Index]);
        std::size_t Length = 0;
        std::uint32_t CodePoint = 0;
        if (Lead < 0x80)
        {
            ++Index;
            continue;
        }
        if (Lead >= 0xC2 && Lead <= 0xDF)
        {
            Length = 2;
            CodePoint = Lead & 0x1Fu;
        }
        else if (Lead >= 0xE0 && Lead <= 0xEF)
        {
            Length = 3;
            CodePoint = Lead & 0x0Fu;
        }
        else if (Lead >= 0xF0 && Lead <= 0xF4)
        {
            Length = 4;
            CodePoint = Lead & 0x07u;
        }
        else
        {
            return false;
        }
        if (Index + Length > Text.size())
        {
            return false;
        }
        for (std::size_t Offset = 1; Offset < Length; ++Offset)
        {
            const auto Next = static_cast<unsigned char>(Text[Index + Offset]);
            if ((Next & 0xC0u) != 0x80u)
            {
                return false;
            }
            CodePoint = (CodePoint << 6) | (Next & 0x3Fu);
        }
        const bool Overlong = (Length == 3 && CodePoint < 0x800) || (Length == 4 && CodePoint < 0x10000);
        const bool Surrogate = CodePoint >= 0xD800 && CodePoint <= 0xDFFF;
        if (Overlong || Surrogate || CodePoint > 0x10FFFF)
        {
            return false;
        }
        Index += Length;
    }
    return true;
}

} // namespace PoolToolCore::Detail
