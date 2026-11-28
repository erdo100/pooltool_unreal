// PoolToolCore: the binary trajectory frame (CONTRACT.md 4.1 and 4.2).

#include "PoolToolCore/TrajectoryFrame.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_set>
#include <utility>

#include "ByteIO.h"

namespace PoolToolCore
{
namespace
{

constexpr double UnitQuaternionTolerance = 1e-3;
constexpr double IdentityTolerance = 1e-4;

Result<Trajectory> TrajectoryFailure(std::string Message)
{
    Result<Trajectory> Failed;
    Failed.Error = std::move(Message);
    return Failed;
}

std::string BallName(const std::string& Id)
{
    return "'" + Detail::Printable(Id) + "'";
}

/** Copies Count samples starting at Bytes, converting from little-endian if needed. */
void ReadSamples(const std::uint8_t* Bytes, std::size_t Count, std::vector<Sample>& Out)
{
    Out.resize(Count);
    if constexpr (std::endian::native == std::endian::little)
    {
        if (Count > 0)
        {
            std::memcpy(Out.data(), Bytes, Count * SampleBytes);
        }
    }
    else
    {
        for (std::size_t Index = 0; Index < Count; ++Index)
        {
            const std::uint8_t* At = Bytes + Index * SampleBytes;
            Sample& Into = Out[Index];
            Into.T = Detail::ReadF32(At + 0);
            Into.X = Detail::ReadF32(At + 4);
            Into.Y = Detail::ReadF32(At + 8);
            Into.Z = Detail::ReadF32(At + 12);
            Into.QW = Detail::ReadF32(At + 16);
            Into.QX = Detail::ReadF32(At + 20);
            Into.QY = Detail::ReadF32(At + 24);
            Into.QZ = Detail::ReadF32(At + 28);
        }
    }
}

/** Empty if the samples of Track follow the contract, otherwise the reason. */
std::string CheckSamples(const BallTrack& Track)
{
    float PreviousTime = -std::numeric_limits<float>::infinity();
    for (std::size_t Index = 0; Index < Track.Samples.size(); ++Index)
    {
        const Sample& Each = Track.Samples[Index];
        const float Values[8] = {Each.T, Each.X, Each.Y, Each.Z, Each.QW, Each.QX, Each.QY, Each.QZ};
        for (const float Value : Values)
        {
            if (!std::isfinite(Value))
            {
                return "ball " + BallName(Track.Id) + ", sample " + std::to_string(Index) +
                       ": a value is not finite";
            }
        }
        if (Each.T < PreviousTime)
        {
            return "ball " + BallName(Track.Id) + ", sample " + std::to_string(Index) + ": time " +
                   Detail::FormatNumber(Each.T) + " s comes after " + Detail::FormatNumber(PreviousTime) +
                   " s; times must not decrease";
        }
        PreviousTime = Each.T;
        const double Length = std::sqrt(double(Each.QW) * double(Each.QW) + double(Each.QX) * double(Each.QX) +
                                        double(Each.QY) * double(Each.QY) + double(Each.QZ) * double(Each.QZ));
        if (std::abs(Length - 1.0) > UnitQuaternionTolerance)
        {
            return "ball " + BallName(Track.Id) + ", sample " + std::to_string(Index) +
                   ": the rotation is not a unit quaternion (length " + Detail::FormatNumber(Length) + ")";
        }
    }
    const Sample& First = Track.Samples.front();
    if (std::abs(std::abs(double(First.QW)) - 1.0) > IdentityTolerance || std::abs(First.QX) > IdentityTolerance ||
        std::abs(First.QY) > IdentityTolerance || std::abs(First.QZ) > IdentityTolerance)
    {
        return "ball " + BallName(Track.Id) + ": the first rotation must be the identity, got (" +
               Detail::FormatNumber(First.QW) + ", " + Detail::FormatNumber(First.QX) + ", " +
               Detail::FormatNumber(First.QY) + ", " + Detail::FormatNumber(First.QZ) + ")";
    }
    return {};
}

} // namespace

double BallTrack::StartTime() const noexcept
{
    return Samples.empty() ? 0.0 : double(Samples.front().T);
}

double BallTrack::EndTime() const noexcept
{
    return Samples.empty() ? 0.0 : double(Samples.back().T);
}

const BallTrack* Trajectory::FindBall(std::string_view Id) const noexcept
{
    const std::ptrdiff_t Index = FindBallIndex(Id);
    return Index < 0 ? nullptr : &Balls[static_cast<std::size_t>(Index)];
}

std::ptrdiff_t Trajectory::FindBallIndex(std::string_view Id) const noexcept
{
    for (std::size_t Index = 0; Index < Balls.size(); ++Index)
    {
        if (Balls[Index].Id == Id)
        {
            return static_cast<std::ptrdiff_t>(Index);
        }
    }
    return -1;
}

double Trajectory::EndTime() const noexcept
{
    double End = 0.0;
    bool Any = false;
    for (const BallTrack& Track : Balls)
    {
        if (!Track.Samples.empty())
        {
            End = Any ? (std::max)(End, Track.EndTime()) : Track.EndTime();
            Any = true;
        }
    }
    return End;
}

Result<Trajectory> ParseTrajectoryFrame(std::span<const std::uint8_t> Bytes)
{
    const std::size_t Size = Bytes.size();
    if (Size < TrajectoryHeaderBytes)
    {
        return TrajectoryFailure("trajectory frame of " + std::to_string(Size) + " bytes has no header (" +
                       std::to_string(TrajectoryHeaderBytes) + " bytes)");
    }
    const std::uint8_t* Data = Bytes.data();
    if (std::memcmp(Data, TrajectoryMagic, sizeof(TrajectoryMagic)) != 0)
    {
        return TrajectoryFailure("not a trajectory frame: magic '" +
                       Detail::Printable(std::string_view(reinterpret_cast<const char*>(Data), 4)) +
                       "', expected 'PTTR'");
    }
    Trajectory Frame;
    Frame.Version = Detail::ReadU16(Data + 4);
    if (Frame.Version != TrajectoryFormatVersion)
    {
        return TrajectoryFailure("trajectory format version " + std::to_string(Frame.Version) + " is not supported (expected " +
                       std::to_string(TrajectoryFormatVersion) + ")");
    }
    const std::size_t BallCount = Detail::ReadU16(Data + 6);
    Frame.Dt = Detail::ReadF32(Data + 8);
    if (!std::isfinite(Frame.Dt) || !(Frame.Dt > 0.0f))
    {
        return TrajectoryFailure("trajectory frame has dt " + Detail::FormatNumber(Frame.Dt) + "; it must be finite and positive");
    }

    const std::size_t TableEnd = TrajectoryHeaderBytes + BallEntryBytes * BallCount;
    if (TableEnd > Size)
    {
        return TrajectoryFailure("trajectory frame ends inside the ball table: " + std::to_string(BallCount) + " balls need " +
                       std::to_string(TableEnd) + " bytes, the frame has " + std::to_string(Size));
    }

    std::vector<std::uint32_t> Counts(BallCount);
    std::unordered_set<std::string> Seen;
    Frame.Balls.resize(BallCount);
    for (std::size_t Index = 0; Index < BallCount; ++Index)
    {
        const std::uint8_t* Entry = Data + TrajectoryHeaderBytes + BallEntryBytes * Index;
        const auto* RawId = reinterpret_cast<const char*>(Entry);
        const std::size_t IdLength =
            static_cast<std::size_t>(std::find(RawId, RawId + BallIdBytes, '\0') - RawId);
        const std::string EntryName = "ball entry " + std::to_string(Index);
        if (IdLength == 0)
        {
            return TrajectoryFailure(EntryName + " has an empty id");
        }
        for (std::size_t Padding = IdLength; Padding < BallIdBytes; ++Padding)
        {
            if (RawId[Padding] != '\0')
            {
                return TrajectoryFailure(EntryName + ": the id is not zero-padded ('" +
                               Detail::Printable(std::string_view(RawId, BallIdBytes)) + "')");
            }
        }
        BallTrack& Track = Frame.Balls[Index];
        Track.Id.assign(RawId, IdLength);
        if (!Detail::IsValidUtf8(Track.Id))
        {
            return TrajectoryFailure(EntryName + ": the id '" + Detail::Printable(Track.Id) + "' is not valid UTF-8");
        }
        if (!Seen.insert(Track.Id).second)
        {
            return TrajectoryFailure("ball id " + BallName(Track.Id) + " appears twice");
        }
        Counts[Index] = Detail::ReadU32(Entry + BallIdBytes);
        Track.Flags = Detail::ReadU32(Entry + BallIdBytes + 4);
        if ((Track.Flags & ~BallFlag::Known) != 0)
        {
            return TrajectoryFailure("ball " + BallName(Track.Id) + " has unknown flags " + std::to_string(Track.Flags) +
                           " (protocol v1 defines 1 POCKETED and 2 LEFT_TABLE)");
        }
        if (Counts[Index] == 0)
        {
            return TrajectoryFailure("ball " + BallName(Track.Id) + " has no samples");
        }
    }

    // 64-bit sums: 65535 balls of 2^32 samples cannot overflow them.
    std::uint64_t Offset = TableEnd;
    for (std::size_t Index = 0; Index < BallCount; ++Index)
    {
        const std::uint64_t BlockBytes = std::uint64_t(Counts[Index]) * SampleBytes;
        if (Offset + BlockBytes > Size)
        {
            return TrajectoryFailure("trajectory frame ends inside the samples of " + BallName(Frame.Balls[Index].Id) + ": " +
                           std::to_string(Counts[Index]) + " samples need " + std::to_string(BlockBytes) +
                           " bytes from offset " + std::to_string(Offset) + ", the frame has " + std::to_string(Size));
        }
        ReadSamples(Data + Offset, Counts[Index], Frame.Balls[Index].Samples);
        Offset += BlockBytes;
    }
    if (Offset != Size)
    {
        return TrajectoryFailure(std::to_string(Size - Offset) + " bytes after the last sample");
    }

    for (const BallTrack& Track : Frame.Balls)
    {
        std::string Problem = CheckSamples(Track);
        if (!Problem.empty())
        {
            return TrajectoryFailure(std::move(Problem));
        }
    }

    Result<Trajectory> Parsed;
    Parsed.Value = std::move(Frame);
    return Parsed;
}

Result<std::vector<std::uint8_t>> EncodeTrajectoryFrame(const Trajectory& Frame)
{
    Result<std::vector<std::uint8_t>> Encoded;
    if (Frame.Balls.size() > 0xFFFF)
    {
        Encoded.Error = "at most 65535 balls, got " + std::to_string(Frame.Balls.size());
        return Encoded;
    }
    std::size_t Total = TrajectoryHeaderBytes + BallEntryBytes * Frame.Balls.size();
    for (const BallTrack& Track : Frame.Balls)
    {
        if (Track.Id.empty() || Track.Id.size() > BallIdBytes)
        {
            Encoded.Error = "ball id " + BallName(Track.Id) + " must be 1 to 32 bytes long";
            return Encoded;
        }
        if (Track.Samples.size() > 0xFFFFFFFFu)
        {
            Encoded.Error = "ball " + BallName(Track.Id) + " has more than 2^32 - 1 samples";
            return Encoded;
        }
        Total += Track.Samples.size() * SampleBytes;
    }

    std::vector<std::uint8_t>& Out = Encoded.Value;
    Out.reserve(Total);
    Out.insert(Out.end(), std::begin(TrajectoryMagic), std::end(TrajectoryMagic));
    Detail::AppendU16(Out, TrajectoryFormatVersion);
    Detail::AppendU16(Out, static_cast<std::uint16_t>(Frame.Balls.size()));
    Detail::AppendF32(Out, Frame.Dt);
    Detail::AppendU32(Out, 0);
    for (const BallTrack& Track : Frame.Balls)
    {
        Out.insert(Out.end(), Track.Id.begin(), Track.Id.end());
        Out.insert(Out.end(), BallIdBytes - Track.Id.size(), std::uint8_t{0});
        Detail::AppendU32(Out, static_cast<std::uint32_t>(Track.Samples.size()));
        Detail::AppendU32(Out, Track.Flags);
    }
    for (const BallTrack& Track : Frame.Balls)
    {
        for (const Sample& Each : Track.Samples)
        {
            for (const float Value : {Each.T, Each.X, Each.Y, Each.Z, Each.QW, Each.QX, Each.QY, Each.QZ})
            {
                Detail::AppendF32(Out, Value);
            }
        }
    }
    return Encoded;
}

} // namespace PoolToolCore
