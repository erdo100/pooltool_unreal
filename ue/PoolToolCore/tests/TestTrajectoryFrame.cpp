// Tests of TrajectoryFrame.h on hand-built frames: round trip and every rejection.

#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "MiniTest.h"
#include "PoolToolCore/TrajectoryFrame.h"

using namespace PoolToolCore;

namespace
{

using Bytes = std::vector<std::uint8_t>;

BallTrack Ball(std::string Id, std::uint32_t Flags, std::vector<Sample> Samples)
{
    BallTrack Track;
    Track.Id = std::move(Id);
    Track.Flags = Flags;
    Track.Samples = std::move(Samples);
    return Track;
}

Trajectory TwoBalls()
{
    Trajectory Frame;
    Frame.Dt = 0.01f;
    Frame.Balls.push_back(Ball("cue", BallFlag::Pocketed,
                               {Sample{0.0f, 0.5f, 1.0f, 0.028575f, 1, 0, 0, 0},
                                Sample{0.01f, 0.5f, 1.02f, 0.028575f, 0.99f, 0.141067f, 0.0f, 0.0f},
                                Sample{0.02f, 0.5f, 1.04f, 0.028575f, 0.96f, 0.28f, 0.0f, 0.0f}}));
    Frame.Balls.push_back(Ball("1", 0,
                               {Sample{0.0f, 0.5f, 1.5f, 0.028575f, 1, 0, 0, 0},
                                Sample{0.02f, 0.5f, 1.5f, 0.028575f, 1, 0, 0, 0}}));
    return Frame;
}

Bytes Encode(const Trajectory& Frame)
{
    Result<Bytes> Encoded = EncodeTrajectoryFrame(Frame);
    return Encoded.Ok() ? Encoded.Value : Bytes{};
}

std::string ParseError(const Bytes& Data)
{
    const Result<Trajectory> Parsed = ParseTrajectoryFrame(Data);
    return Parsed.Ok() ? std::string("(parsed fine)") : Parsed.Error;
}

void PutU32(Bytes& Data, std::size_t Offset, std::uint32_t Value)
{
    for (int Index = 0; Index < 4; ++Index)
    {
        Data[Offset + Index] = static_cast<std::uint8_t>(Value >> (8 * Index));
    }
}

void PutF32(Bytes& Data, std::size_t Offset, float Value)
{
    PutU32(Data, Offset, std::bit_cast<std::uint32_t>(Value));
}

/** Offset of float Field (0 t ... 7 qz) of sample Index of the first ball of TwoBalls(). */
constexpr std::size_t FirstBallFloat(std::size_t Index, std::size_t Field)
{
    return TrajectoryHeaderBytes + 2 * BallEntryBytes + Index * SampleBytes + Field * 4;
}

} // namespace

PT_TEST(FrameRoundTrip)
{
    const Trajectory Frame = TwoBalls();
    const Bytes Data = Encode(Frame);
    PT_REQUIRE(Data.size() == TrajectoryHeaderBytes + 2 * BallEntryBytes + 5 * SampleBytes);
    PT_EXPECT(std::memcmp(Data.data(), "PTTR\x01\x00\x02\x00", 8) == 0);
    const Result<Trajectory> Parsed = ParseTrajectoryFrame(Data);
    PT_REQUIRE(Parsed.Ok());
    PT_EXPECT(Parsed.Value.Version == 1);
    PT_EXPECT(Parsed.Value.Dt == 0.01f);
    PT_REQUIRE(Parsed.Value.Balls.size() == 2);
    PT_EXPECT(Parsed.Value.Balls[0].Id == "cue");
    PT_EXPECT(Parsed.Value.Balls[0].IsPocketed() && !Parsed.Value.Balls[0].LeavesTable());
    PT_EXPECT(Parsed.Value.Balls[1].Id == "1" && Parsed.Value.Balls[1].Flags == 0);
    PT_EXPECT(Parsed.Value.Balls[0].Samples.size() == 3 && Parsed.Value.Balls[1].Samples.size() == 2);
    PT_EXPECT(std::memcmp(Parsed.Value.Balls[0].Samples.data(), Frame.Balls[0].Samples.data(), 3 * SampleBytes) ==
              0);
    PT_EXPECT(Parsed.Value.FindBall("1") == &Parsed.Value.Balls[1]);
    PT_EXPECT(Parsed.Value.FindBall("2") == nullptr);
    PT_EXPECT(Parsed.Value.FindBallIndex("cue") == 0);
    PT_EXPECT_NEAR(Parsed.Value.EndTime(), 0.02f, 0.0);
    PT_EXPECT(Encode(Parsed.Value) == Data);
}

PT_TEST(FrameWithoutBallsIsValid)
{
    const Bytes Data = Encode(Trajectory{});
    PT_EXPECT(Data.size() == TrajectoryHeaderBytes);
    const Result<Trajectory> Parsed = ParseTrajectoryFrame(Data);
    PT_REQUIRE(Parsed.Ok());
    PT_EXPECT(Parsed.Value.Balls.empty());
    PT_EXPECT(Parsed.Value.EndTime() == 0.0);
}

PT_TEST(IdOfExactly32BytesHasNoTerminator)
{
    Trajectory Frame = TwoBalls();
    Frame.Balls[1].Id = "abcdefghijklmnopqrstuvwxyz012345";
    const Result<Trajectory> Parsed = ParseTrajectoryFrame(Encode(Frame));
    PT_REQUIRE(Parsed.Ok());
    PT_EXPECT(Parsed.Value.Balls[1].Id == "abcdefghijklmnopqrstuvwxyz012345");

    Frame.Balls[1].Id += "6";
    PT_EXPECT_CONTAINS(EncodeTrajectoryFrame(Frame).Error, "must be 1 to 32 bytes");
    Frame.Balls[1].Id.clear();
    PT_EXPECT_CONTAINS(EncodeTrajectoryFrame(Frame).Error, "must be 1 to 32 bytes");
}

PT_TEST(Utf8IdsSurvive)
{
    Trajectory Frame = TwoBalls();
    Frame.Balls[1].Id = "kugel \xc3\xbc \xe2\x82\xac \xf0\x9f\x8e\xb1"; // u-umlaut, euro, billiard ball
    const Result<Trajectory> Parsed = ParseTrajectoryFrame(Encode(Frame));
    PT_REQUIRE(Parsed.Ok());
    PT_EXPECT(Parsed.Value.Balls[1].Id == Frame.Balls[1].Id);
}

PT_TEST(RejectsShortAndForeignData)
{
    PT_EXPECT_CONTAINS(ParseError({}), "trajectory frame of 0 bytes has no header");
    const Bytes Data = Encode(TwoBalls());
    PT_EXPECT_CONTAINS(ParseError(Bytes(Data.begin(), Data.begin() + 15)), "of 15 bytes has no header");
    Bytes Foreign = Data;
    std::memcpy(Foreign.data(), "PTIM", 4);
    PT_EXPECT_CONTAINS(ParseError(Foreign), "not a trajectory frame: magic 'PTIM'");
    Foreign[0] = 0;
    PT_EXPECT_CONTAINS(ParseError(Foreign), "magic '\\x00TIM'");
}

PT_TEST(RejectsOtherVersions)
{
    Bytes Data = Encode(TwoBalls());
    Data[4] = 2;
    PT_EXPECT_CONTAINS(ParseError(Data), "trajectory format version 2 is not supported");
}

PT_TEST(RejectsBadDt)
{
    for (const float Dt : {0.0f, -0.01f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
    {
        Bytes Data = Encode(TwoBalls());
        PutF32(Data, 8, Dt);
        PT_EXPECT_CONTAINS(ParseError(Data), "it must be finite and positive");
    }
}

PT_TEST(IgnoresTheReservedField)
{
    Bytes Data = Encode(TwoBalls());
    PutU32(Data, 12, 0xDEADBEEF);
    PT_EXPECT(ParseTrajectoryFrame(Data).Ok()); // as ptserver's decode_shot
}

PT_TEST(RejectsATruncatedBallTable)
{
    const Bytes Data = Encode(TwoBalls());
    const Bytes Cut(Data.begin(), Data.begin() + TrajectoryHeaderBytes + BallEntryBytes + 39);
    PT_EXPECT_CONTAINS(ParseError(Cut), "ends inside the ball table: 2 balls need 96 bytes, the frame has 95");
}

PT_TEST(RejectsBadIds)
{
    const std::size_t SecondId = TrajectoryHeaderBytes + BallEntryBytes;
    Bytes Empty = Encode(TwoBalls());
    Empty[SecondId] = 0;
    PT_EXPECT_CONTAINS(ParseError(Empty), "ball entry 1 has an empty id");

    Bytes Padding = Encode(TwoBalls());
    Padding[SecondId + 5] = 'x';
    PT_EXPECT_CONTAINS(ParseError(Padding), "ball entry 1: the id is not zero-padded");

    Bytes Utf8 = Encode(TwoBalls());
    Utf8[SecondId] = 0xC3; // a lead byte without its continuation
    PT_EXPECT_CONTAINS(ParseError(Utf8), "ball entry 1: the id '\\xc3' is not valid UTF-8");
    for (const char* Invalid : {"\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe0\x80\xaf", "\xff"})
    {
        Trajectory Frame = TwoBalls();
        Frame.Balls[1].Id = Invalid; // overlong, surrogate, beyond U+10FFFF, overlong, never valid
        PT_EXPECT_CONTAINS(ParseError(Encode(Frame)), "is not valid UTF-8");
    }

    Trajectory Twice = TwoBalls();
    Twice.Balls[1].Id = "cue";
    PT_EXPECT_CONTAINS(ParseError(Encode(Twice)), "ball id 'cue' appears twice");
}

PT_TEST(RejectsUnknownFlagsAndEmptyBalls)
{
    Trajectory Flagged = TwoBalls();
    Flagged.Balls[1].Flags = 8; // bit 2 (4) is ABSENT since wave D; bit 3 is unknown
    PT_EXPECT_CONTAINS(ParseError(Encode(Flagged)), "ball '1' has unknown flags 8");

    Trajectory Empty = TwoBalls();
    Empty.Balls[1].Samples.clear();
    PT_EXPECT_CONTAINS(ParseError(Encode(Empty)), "ball '1' has no samples");
}

PT_TEST(RejectsWrongSizes)
{
    const Bytes Data = Encode(TwoBalls());
    PT_EXPECT_CONTAINS(ParseError(Bytes(Data.begin(), Data.end() - 4)),
                       "trajectory frame ends inside the samples of '1'");
    Bytes Long = Data;
    Long.push_back(0);
    Long.push_back(0);
    PT_EXPECT_CONTAINS(ParseError(Long), "2 bytes after the last sample");

    Bytes Huge = Data; // a sample count no frame can hold, overflowing 32-bit arithmetic
    PutU32(Huge, TrajectoryHeaderBytes + BallIdBytes, 0xFFFFFFFFu);
    PT_EXPECT_CONTAINS(ParseError(Huge), "trajectory frame ends inside the samples of 'cue': 4294967295 samples need "
                                         "137438953440 bytes from offset 96, the frame has 256");
}

PT_TEST(RejectsNonFiniteValues)
{
    for (std::size_t Field = 0; Field < FloatsPerSample; ++Field)
    {
        Bytes Data = Encode(TwoBalls());
        PutF32(Data, FirstBallFloat(1, Field), std::numeric_limits<float>::quiet_NaN());
        PT_EXPECT_CONTAINS(ParseError(Data), "ball 'cue', sample 1: a value is not finite");
    }
}

PT_TEST(RejectsTimeGoingBack)
{
    Bytes Data = Encode(TwoBalls());
    PutF32(Data, FirstBallFloat(2, 0), 0.005f);
    PT_EXPECT_CONTAINS(ParseError(Data), "ball 'cue', sample 2: time 0.005 s comes after 0.01 s");

    Bytes Equal = Encode(TwoBalls()); // equal neighbours are allowed
    PutF32(Equal, FirstBallFloat(2, 0), 0.01f);
    PT_EXPECT(ParseTrajectoryFrame(Equal).Ok());
}

PT_TEST(RejectsRotationsThatAreNotUnit)
{
    Bytes Data = Encode(TwoBalls());
    PutF32(Data, FirstBallFloat(2, 4), 0.9f);
    PT_EXPECT_CONTAINS(ParseError(Data), "ball 'cue', sample 2: the rotation is not a unit quaternion");

    Bytes Close = Encode(TwoBalls()); // float rounding of a unit quaternion is fine
    PutF32(Close, FirstBallFloat(2, 4), 0.96f + 1e-6f);
    PT_EXPECT(ParseTrajectoryFrame(Close).Ok());
}

PT_TEST(RejectsAFirstRotationOtherThanTheIdentity)
{
    Trajectory Frame = TwoBalls();
    Frame.Balls[1].Samples[0] = Sample{0.0f, 0.5f, 1.5f, 0.028575f, 0.0f, 1.0f, 0.0f, 0.0f};
    PT_EXPECT_CONTAINS(ParseError(Encode(Frame)), "ball '1': the first rotation must be the identity, got (0, 1, 0, 0)");

    Frame.Balls[1].Samples[0] = Sample{0.0f, 0.5f, 1.5f, 0.028575f, -1.0f, 0.0f, 0.0f, 0.0f};
    PT_EXPECT(ParseTrajectoryFrame(Encode(Frame)).Ok()); // -1 is the identity too
}

PT_TEST(ParseNeverReadsPastTheBuffer)
{
    // Every prefix of a valid frame is rejected cleanly (run under a debugger or
    // sanitizer, an overread would show here).
    const Bytes Data = Encode(TwoBalls());
    for (std::size_t Length = 0; Length < Data.size(); ++Length)
    {
        const Bytes Prefix(Data.begin(), Data.begin() + static_cast<std::ptrdiff_t>(Length));
        PT_EXPECT(!ParseTrajectoryFrame(Prefix).Ok());
    }
}
