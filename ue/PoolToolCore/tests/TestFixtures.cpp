// Tests against frames written by ptserver itself (make_fixtures.py, --fixtures) and,
// once A3's golden shots are in ue/fixtures, against those (--golden).
//
// The expected values were computed in Python independently of this code: the
// interpolation through axis and angle, the conversion through rotation matrices.

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "MiniTest.h"
#include "PoolToolCore/ImageFrame.h"
#include "PoolToolCore/Sampling.h"
#include "PoolToolCore/TrajectoryFrame.h"

using namespace PoolToolCore;

namespace
{

using Bytes = std::vector<std::uint8_t>;

constexpr double LocationTolerance = 1e-9;  // centimetres
constexpr double RotationTolerance = 1e-9;  // per quaternion component

std::filesystem::path FixturePath(const std::string& Name)
{
    return std::filesystem::path(MiniTest::Current().FixtureDir) / Name;
}

bool ReadFile(const std::filesystem::path& Path, Bytes& Out)
{
    std::ifstream File(Path, std::ios::binary);
    if (!File)
    {
        return false;
    }
    Out.assign(std::istreambuf_iterator<char>(File), std::istreambuf_iterator<char>());
    return true;
}

std::vector<std::vector<std::string>> ReadRecords(const std::filesystem::path& Path)
{
    std::vector<std::vector<std::string>> Records;
    std::ifstream File(Path);
    std::string Line;
    while (std::getline(File, Line))
    {
        std::istringstream Words(Line);
        std::vector<std::string> Record;
        for (std::string Word; Words >> Word;)
        {
            Record.push_back(Word);
        }
        if (!Record.empty())
        {
            Records.push_back(std::move(Record));
        }
    }
    return Records;
}

double ToDouble(const std::string& Text)
{
    double Value = std::nan("");
    std::from_chars(Text.data(), Text.data() + Text.size(), Value);
    return Value;
}

std::size_t ToSize(const std::string& Text)
{
    std::size_t Value = 0;
    std::from_chars(Text.data(), Text.data() + Text.size(), Value);
    return Value;
}

std::string FromHex(const std::string& Hex)
{
    std::string Text;
    for (std::size_t Index = 0; Index + 1 < Hex.size(); Index += 2)
    {
        unsigned Byte = 0;
        std::from_chars(Hex.data() + Index, Hex.data() + Index + 2, Byte, 16);
        Text.push_back(static_cast<char>(Byte));
    }
    return Text;
}

/** Checks one shot fixture: <Name>.pttr against <Name>.expected.txt. */
void CheckShot(const std::string& Name)
{
    Bytes Data;
    PT_REQUIRE(ReadFile(FixturePath(Name + ".pttr"), Data));
    const auto Records = ReadRecords(FixturePath(Name + ".expected.txt"));
    PT_REQUIRE(!Records.empty() && Records[0][0] == "frame" && Records[0].size() == 5);

    const Result<Trajectory> Parsed = ParseTrajectoryFrame(Data);
    if (!Parsed.Ok())
    {
        MiniTest::Fail(__FILE__, __LINE__, Name + ": " + Parsed.Error);
        return;
    }
    const Trajectory& Frame = Parsed.Value;
    PT_EXPECT(Data.size() == ToSize(Records[0][1]));
    PT_EXPECT(double(Frame.Dt) == ToDouble(Records[0][2]));
    PT_REQUIRE(Frame.Balls.size() == ToSize(Records[0][3]));
    PT_EXPECT(Frame.EndTime() == ToDouble(Records[0][4]));

    // Encoding what was parsed gives back ptserver's bytes exactly.
    const Result<Bytes> Again = EncodeTrajectoryFrame(Frame);
    PT_EXPECT(Again.Ok() && Again.Value == Data);

    int Poses = 0, Hidden = 0, Interpolated = 0;
    for (const auto& Record : Records)
    {
        if (Record[0] == "ball")
        {
            PT_REQUIRE(Record.size() == 5);
            const BallTrack& Track = Frame.Balls[ToSize(Record[1])];
            PT_EXPECT(Track.Id == FromHex(Record[2]));
            PT_EXPECT(Track.Flags == ToSize(Record[3]));
            PT_EXPECT(Track.Samples.size() == ToSize(Record[4]));
        }
        else if (Record[0] == "sample")
        {
            PT_REQUIRE(Record.size() == 11);
            const Sample& Each = Frame.Balls[ToSize(Record[1])].Samples[ToSize(Record[2])];
            const float Values[8] = {Each.T, Each.X, Each.Y, Each.Z, Each.QW, Each.QX, Each.QY, Each.QZ};
            for (std::size_t Field = 0; Field < 8; ++Field)
            {
                PT_EXPECT(double(Values[Field]) == ToDouble(Record[3 + Field])); // bit for bit
            }
        }
        else if (Record[0] == "pose")
        {
            PT_REQUIRE(Record.size() == 11);
            const BallTrack& Track = Frame.Balls[ToSize(Record[1])];
            const double Time = ToDouble(Record[2]);
            const UePose Pose = SampleBallUnreal(Track, Time);
            const bool Visible = ToDouble(Record[3]) != 0.0;
            if (Pose.Visible != Visible)
            {
                MiniTest::Fail(__FILE__, __LINE__,
                               Name + " ball " + Record[1] + " at t = " + Record[2] + ": visibility differs");
            }
            PT_EXPECT_NEAR(Pose.Location.X, ToDouble(Record[4]), LocationTolerance);
            PT_EXPECT_NEAR(Pose.Location.Y, ToDouble(Record[5]), LocationTolerance);
            PT_EXPECT_NEAR(Pose.Location.Z, ToDouble(Record[6]), LocationTolerance);
            // Python's quaternion has W >= 0; q and -q are the same rotation.
            const double Sign = Pose.Rotation.W < 0.0 ? -1.0 : 1.0;
            PT_EXPECT_NEAR(Sign * Pose.Rotation.X, ToDouble(Record[7]), RotationTolerance);
            PT_EXPECT_NEAR(Sign * Pose.Rotation.Y, ToDouble(Record[8]), RotationTolerance);
            PT_EXPECT_NEAR(Sign * Pose.Rotation.Z, ToDouble(Record[9]), RotationTolerance);
            PT_EXPECT_NEAR(Sign * Pose.Rotation.W, ToDouble(Record[10]), RotationTolerance);
            ++Poses;
            Hidden += Visible ? 0 : 1;
            Interpolated += (Time > Track.StartTime() && Time < Track.EndTime()) ? 1 : 0;
        }
    }
    std::printf("    %s: %zu balls, %zu bytes, %d poses (%d interpolated, %d hidden)\n", Name.c_str(),
                Frame.Balls.size(), Data.size(), Poses, Interpolated, Hidden);
    PT_EXPECT(Poses > 0 && Interpolated > 0);
}

} // namespace

PT_FIXTURE_TEST(PtserverExampleShot)
{
    CheckShot("example");
}

PT_FIXTURE_TEST(PtserverNineBallBreak)
{
    CheckShot("nineball_break");
}

PT_FIXTURE_TEST(PtserverUnevenTracks)
{
    // Different sample counts, equal times at the end, a UTF-8 id and a 32-byte id,
    // POCKETED and LEFT_TABLE: written by ptserver's encode_tracks.
    CheckShot("uneven");
    Bytes Data;
    PT_REQUIRE(ReadFile(FixturePath("uneven.pttr"), Data));
    const Result<Trajectory> Parsed = ParseTrajectoryFrame(Data);
    PT_REQUIRE(Parsed.Ok());
    PT_REQUIRE(Parsed.Value.Balls.size() == 3);
    PT_EXPECT(Parsed.Value.Balls[1].Id == "sparse \xc3\xbc");
    PT_EXPECT(Parsed.Value.Balls[2].Id == "abcdefghijklmnopqrstuvwxyz012345");
    PT_EXPECT(Parsed.Value.Balls[0].Samples.size() != Parsed.Value.Balls[1].Samples.size());
    PT_EXPECT(Parsed.Value.Balls[1].LeavesTable());
}

PT_FIXTURE_TEST(PtserverImageFrames)
{
    const auto Records = ReadRecords(FixturePath("image.expected.txt"));
    PT_REQUIRE(Records.size() == 3 && Records[0].size() == 5 && Records[1].size() == 2 && Records[2].size() == 2);
    const std::uint32_t Width = static_cast<std::uint32_t>(ToSize(Records[0][1]));
    const std::uint32_t Height = static_cast<std::uint32_t>(ToSize(Records[0][2]));
    const std::string Rgb = FromHex(Records[1][1]);
    const std::string Gray = FromHex(Records[2][1]);

    for (const bool IsGray : {false, true})
    {
        Bytes Data;
        PT_REQUIRE(ReadFile(FixturePath(IsGray ? "image_gray.ptim" : "image_rgb.ptim"), Data));
        const Result<ImageFrame> Parsed = ParseImageFrame(Data);
        PT_REQUIRE(Parsed.Ok());
        PT_EXPECT(Parsed.Value.Width == Width && Parsed.Value.Height == Height);
        PT_EXPECT(Parsed.Value.Channels == (IsGray ? 1 : 3));
        PT_EXPECT(Parsed.Value.Index == ToSize(Records[0][IsGray ? 4 : 3]));
        const std::string& Expected = IsGray ? Gray : Rgb;
        PT_EXPECT(std::equal(Parsed.Value.Pixels.begin(), Parsed.Value.Pixels.end(), Expected.begin(), Expected.end(),
                             [](std::uint8_t A, char B) { return A == static_cast<std::uint8_t>(B); }));
        const Result<Bytes> Again = EncodeImageFrame(Parsed.Value);
        PT_EXPECT(Again.Ok() && Again.Value == Data);
    }

    // What Unreal reads back (BGRA) packs into ptserver's RGB, and into exactly
    // pooltool's gray conversion of it.
    Bytes Bgra;
    for (std::size_t Pixel = 0; Pixel < Rgb.size() / 3; ++Pixel)
    {
        Bgra.push_back(static_cast<std::uint8_t>(Rgb[3 * Pixel + 2]));
        Bgra.push_back(static_cast<std::uint8_t>(Rgb[3 * Pixel + 1]));
        Bgra.push_back(static_cast<std::uint8_t>(Rgb[3 * Pixel + 0]));
        Bgra.push_back(255);
    }
    const Bytes PackedRgb = PackBgra8(Bgra.data(), Width, Height, Width, false);
    const Bytes PackedGray = PackBgra8(Bgra.data(), Width, Height, Width, true);
    PT_EXPECT(std::string(PackedRgb.begin(), PackedRgb.end()) == Rgb);
    PT_EXPECT(std::string(PackedGray.begin(), PackedGray.end()) == Gray);
}

PT_GOLDEN_TEST(GoldenFixturesParse)
{
    // A3's golden shots (ue/fixtures/*.pttr): every one parses and re-encodes to the
    // same bytes. Their .expected.json is compared by Unreal's tests (C2).
    const std::filesystem::path Golden(MiniTest::Current().GoldenDir);
    int Count = 0;
    std::error_code Error;
    for (const auto& Entry : std::filesystem::directory_iterator(Golden, Error))
    {
        const std::string Extension = Entry.path().extension().string();
        if (Extension != ".pttr" && Extension != ".bin")
        {
            continue;
        }
        Bytes Data;
        PT_REQUIRE(ReadFile(Entry.path(), Data));
        const Result<Trajectory> Parsed = ParseTrajectoryFrame(Data);
        if (!Parsed.Ok())
        {
            MiniTest::Fail(__FILE__, __LINE__, Entry.path().filename().string() + ": " + Parsed.Error);
            continue;
        }
        const Result<Bytes> Again = EncodeTrajectoryFrame(Parsed.Value);
        PT_EXPECT(Again.Ok() && Again.Value == Data);
        ++Count;
    }
    std::printf("    %d golden frames in %s\n", Count, Golden.string().c_str());
}
