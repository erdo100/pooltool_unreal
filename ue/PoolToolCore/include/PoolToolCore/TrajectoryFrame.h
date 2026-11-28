// PoolToolCore: the binary trajectory frame (ue_port/CONTRACT.md, section 4).
//
// Little-endian throughout:
//
//   header   16 bytes   char[4] "PTTR", uint16 version (1), uint16 ball count N,
//                       float32 dt (s, nominal), uint32 reserved (0)
//   balls    N x 40     char[32] id (UTF-8, zero-padded), uint32 sample count,
//                       uint32 flags (bit 0 POCKETED, bit 1 LEFT_TABLE, bit 2 ABSENT)
//   samples  per ball, in entry order: count x 8 float32
//                       t (s), x, y, z (m), qw, qx, qy, qz
//
// The reference implementation is ptserver/trajectory.py (encode_shot, decode_shot).
// Positions and rotations stay in pooltool's units and axes here; Units.h and
// Sampling.h convert them for Unreal.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "PoolToolCore/Result.h"

namespace PoolToolCore
{

inline constexpr char TrajectoryMagic[4] = {'P', 'T', 'T', 'R'};
inline constexpr std::uint16_t TrajectoryFormatVersion = 1;
inline constexpr std::size_t TrajectoryHeaderBytes = 16;
inline constexpr std::size_t BallEntryBytes = 40;
inline constexpr std::size_t BallIdBytes = 32;
inline constexpr std::size_t FloatsPerSample = 8;
inline constexpr std::size_t SampleBytes = FloatsPerSample * 4;

/** Bits of a ball entry's flags. */
struct BallFlag
{
    /** The ball ends the shot in a pocket. */
    static constexpr std::uint32_t Pocketed = 1;
    /** The ball leaves the table during the shot. */
    static constexpr std::uint32_t LeftTable = 2;
    /** The ball is not on the table when the shot starts: hidden for the whole shot (wave D). */
    static constexpr std::uint32_t Absent = 4;
    /** Every bit protocol v1 defines; the others must be 0. */
    static constexpr std::uint32_t Known = Pocketed | LeftTable | Absent;
};

/** One sample as stored in the frame: pooltool's units and axes. */
struct Sample
{
    float T = 0.0f;
    float X = 0.0f;
    float Y = 0.0f;
    float Z = 0.0f;
    float QW = 1.0f;
    float QX = 0.0f;
    float QY = 0.0f;
    float QZ = 0.0f;
};
static_assert(sizeof(Sample) == SampleBytes, "Sample must match the frame's 8 float32");

/** One ball's samples. */
struct BallTrack
{
    /** pooltool's ball id ("cue", "1", "white", ...), UTF-8. */
    std::string Id;
    std::uint32_t Flags = 0;
    /** In time order (t non-decreasing); the first rotation is the identity. */
    std::vector<Sample> Samples;

    bool IsPocketed() const noexcept { return (Flags & BallFlag::Pocketed) != 0; }
    bool LeavesTable() const noexcept { return (Flags & BallFlag::LeftTable) != 0; }
    /** Hidden after its last sample (CONTRACT.md 4.3): pocketed or off the table. */
    bool HiddenAfterEnd() const noexcept { return (Flags & (BallFlag::Pocketed | BallFlag::LeftTable)) != 0; }
    /** Not on the table when the shot starts: hidden at every time (CONTRACT.md 4.3). */
    bool IsAbsent() const noexcept { return (Flags & BallFlag::Absent) != 0; }
    /** Time of the first sample, 0 for a ball without samples. */
    double StartTime() const noexcept;
    /** Time of the last sample, 0 for a ball without samples. */
    double EndTime() const noexcept;
};

/** A decoded trajectory frame. */
struct Trajectory
{
    std::uint16_t Version = TrajectoryFormatVersion;
    /** Nominal sample spacing in seconds; playback does not depend on it. */
    float Dt = 0.01f;
    /** In the frame's order, which is the order of pooltool's system.balls. */
    std::vector<BallTrack> Balls;

    /** The ball with this id, or nullptr. */
    const BallTrack* FindBall(std::string_view Id) const noexcept;
    /** Index of the ball with this id, or -1. */
    std::ptrdiff_t FindBallIndex(std::string_view Id) const noexcept;
    /** t_end: the largest time of any ball, where playback ends (0 without balls). */
    double EndTime() const noexcept;
};

/**
 * Decode a trajectory frame and check it against the contract.
 *
 * Structure: magic, version 1, a finite positive dt, a complete ball table, ids that
 * are non-empty, valid UTF-8, zero-padded and unique, no unknown flag bits, at least
 * one sample per ball, and exactly as many bytes as the counts say.
 *
 * Content: every value finite, t non-decreasing per ball, every rotation a unit
 * quaternion (|q| within 1e-3 of 1), and the first rotation the identity (within 1e-4).
 *
 * The reserved header field is ignored, as ptserver's decoder does. Nothing throws;
 * on failure Result::Error says what is wrong and where.
 */
Result<Trajectory> ParseTrajectoryFrame(std::span<const std::uint8_t> Bytes);

/**
 * Encode a trajectory as a frame, byte for byte what ptserver's encode_tracks writes
 * for the same samples. For tests and the mock link: it checks the structure (at most
 * 65535 balls, ids of 1 to 32 bytes) but not the content.
 */
Result<std::vector<std::uint8_t>> EncodeTrajectoryFrame(const Trajectory& Frame);

} // namespace PoolToolCore
