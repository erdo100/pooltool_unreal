// Smoke tests of the drafts in ue/drafts/PoolToolUE against the stand-in headers in
// FakeUnreal/ (NOT Unreal). What they can show before Unreal exists:
//
// - every message Python sends or expects (messages.txt from make_fixtures.py: welcome
//   and error from a running ptserver, shot headers and table geometry from ptserver's
//   functions, the rest built after CONTRACT.md 3.3) is read by the matching FromJson,
//   and ToJson writes back exactly the same fields and values;
// - the envelope and field rules of protocol.decode / require;
// - the FVector/FQuat/FColor wrappers give what PoolToolCore gives.
//
// What they cannot show: that the drafts compile in Unreal, or how Unreal's own JSON
// reader and writer behave (number formatting above all). Wave B/C repeats these as
// Unreal automation tests.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "MiniTest.h"
#include "PoolToolCore/ImageFrame.h"
#include "PoolToolCore/Sampling.h"
#include "PoolToolCore/Units.h"
#include "PtImageFrame.h"
#include "PtProtocol.h"
#include "PtTrajectory.h"
#include "PtUnits.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{

std::string Narrow(const FString& Text)
{
	std::string Out;
	for (const wchar_t Character : Text.Std())
	{
		Out.push_back(Character < 0x80 ? static_cast<char>(Character) : '?');
	}
	return Out;
}

FString Wide(const std::string& Utf8)
{
	return FString(UTF8_TO_TCHAR(Utf8.c_str()));
}

TSharedPtr<FJsonValue> ParseValue(const FString& Text)
{
	TSharedPtr<FJsonValue> Value;
	FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Text), Value);
	return Value;
}

/**
 * Optional fields that wave A added to CONTRACT.md after the drafts were written:
 * hello/welcome/state session and resumed (A6), welcome table_geometries and
 * game_defaults (A2), the table's cushion_width, cushion_height, diamonds and carom
 * (A5), camera up (A5). The drafts ignore them as every receiver ignores unknown
 * fields; wave C adds them to PtProtocol (C1, C3, C5, C7). Any other dropped field fails.
 */
const std::vector<std::string> NotYetInTheDrafts = {
	"session", "resumed", "table_geometries", "game_defaults", "cushion_width",
	"cushion_height", "diamonds", "carom", "up"};

std::vector<std::string> NotYetInTheDraftsSeen;

bool IsNotYetInTheDrafts(const std::string& Field)
{
	return std::find(NotYetInTheDrafts.begin(), NotYetInTheDrafts.end(), Field) != NotYetInTheDrafts.end();
}

/** Python's fields must come back unchanged; C++ may add only the listed defaults. */
void CompareJson(const TSharedPtr<FJsonValue>& Python, const TSharedPtr<FJsonValue>& Cpp, const std::string& Path,
	const std::vector<std::string>& AllowedExtra, std::vector<std::string>& Problems)
{
	if (!Python.IsValid() || !Cpp.IsValid() || Python->Type != Cpp->Type)
	{
		Problems.push_back(Path + ": type differs or missing");
		return;
	}
	switch (Python->Type)
	{
	case EJson::Number:
		if (Python->AsNumber() != Cpp->AsNumber())
		{
			Problems.push_back(Path + ": " + MiniTest::Number(Python->AsNumber()) + " != " + MiniTest::Number(Cpp->AsNumber()));
		}
		break;
	case EJson::String:
		if (Python->AsString() != Cpp->AsString())
		{
			Problems.push_back(Path + ": '" + Narrow(Python->AsString()) + "' != '" + Narrow(Cpp->AsString()) + "'");
		}
		break;
	case EJson::Boolean:
		if (Python->AsBool() != Cpp->AsBool())
		{
			Problems.push_back(Path + ": boolean differs");
		}
		break;
	case EJson::Array:
	{
		const auto& A = Python->AsArray();
		const auto& B = Cpp->AsArray();
		if (A.Num() != B.Num())
		{
			Problems.push_back(Path + ": array length differs");
			return;
		}
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			CompareJson(A[Index], B[Index], Path + "[" + std::to_string(Index) + "]", AllowedExtra, Problems);
		}
		break;
	}
	case EJson::Object:
	{
		const FJsonObject& A = *Python->AsObject();
		const FJsonObject& B = *Cpp->AsObject();
		for (const auto& Entry : A.Values)
		{
			const std::string Child = Path + "." + Narrow(Entry.Key);
			if (!B.HasField(Entry.Key))
			{
				if (IsNotYetInTheDrafts(Narrow(Entry.Key)))
				{
					NotYetInTheDraftsSeen.push_back(Child);
				}
				else
				{
					Problems.push_back(Child + ": dropped by C++");
				}
				continue;
			}
			CompareJson(Entry.Value, B.TryGetField(Entry.Key), Child, AllowedExtra, Problems);
		}
		for (const auto& Entry : B.Values)
		{
			const std::string Child = Path + "." + Narrow(Entry.Key);
			if (!A.HasField(Entry.Key) && std::find(AllowedExtra.begin(), AllowedExtra.end(), Child) == AllowedExtra.end())
			{
				Problems.push_back(Child + ": added by C++");
			}
		}
		break;
	}
	default:
		break;
	}
}

/** Reads Text as TBody, writes it back with the same envelope, and compares with Python's. */
template <class TBody>
void CheckMessage(const std::string& Kind, const FString& Text, const std::vector<std::string>& AllowedExtra = {})
{
	FPtIncoming Incoming;
	FString Error;
	if (!PtProtocol::Parse(Text, Incoming, Error))
	{
		MiniTest::Fail(__FILE__, __LINE__, Kind + ": Parse: " + Narrow(Error));
		return;
	}
	if (Incoming.Envelope.Type != FString(TBody::MessageType))
	{
		MiniTest::Fail(__FILE__, __LINE__, Kind + ": type is " + Narrow(Incoming.Envelope.Type));
	}
	TBody Body;
	if (!PtProtocol::ReadBody(Incoming, Body, Error))
	{
		MiniTest::Fail(__FILE__, __LINE__, Kind + ": FromJson: " + Narrow(Error));
		return;
	}
	FString Written;
	if (!PtProtocol::Serialize(PtProtocol::Build(Body, Incoming.Envelope), Written, Error))
	{
		MiniTest::Fail(__FILE__, __LINE__, Kind + ": Serialize: " + Narrow(Error));
		return;
	}
	std::vector<std::string> Problems;
	CompareJson(ParseValue(Text), ParseValue(Written), Kind, AllowedExtra, Problems);
	for (const std::string& Problem : Problems)
	{
		MiniTest::Fail(__FILE__, __LINE__, Problem);
	}
}

std::string ReadError(const std::string& Json)
{
	FPtIncoming Incoming;
	FString Error;
	if (!PtProtocol::Parse(Wide(Json), Incoming, Error))
	{
		return Narrow(Error);
	}
	FPtShoot Shoot;
	if (!PtProtocol::ReadBody(Incoming, Shoot, Error))
	{
		return Narrow(Error);
	}
	return "(no error)";
}

std::vector<std::uint8_t> ReadBytes(const std::filesystem::path& Path)
{
	std::ifstream File(Path, std::ios::binary);
	return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(File), std::istreambuf_iterator<char>());
}

} // namespace

PT_FIXTURE_TEST(PythonMessagesReadAndWriteBack)
{
	std::ifstream File(std::filesystem::path(MiniTest::Current().FixtureDir) / "messages.txt", std::ios::binary);
	PT_REQUIRE(File.good());
	int Checked = 0;
	for (std::string Line; std::getline(File, Line);)
	{
		const std::size_t Space = Line.find(' ');
		if (Space == std::string::npos)
		{
			continue;
		}
		const std::string Kind = Line.substr(0, Space);
		const FString Text = Wide(Line.substr(Space + 1));
		++Checked;
		if (Kind == "welcome") CheckMessage<FPtWelcome>(Kind, Text);
		else if (Kind == "error") CheckMessage<FPtError>(Kind, Text);
		else if (Kind == "ready") CheckMessage<FPtReady>(Kind, Text);
		else if (Kind == "shot") CheckMessage<FPtShot>(Kind, Text);
		else if (Kind == "show") CheckMessage<FPtShow>(Kind, Text);
		else if (Kind == "render_frames") CheckMessage<FPtRenderFrames>(Kind, Text, {"render_frames.hud"});
		else if (Kind == "state") CheckMessage<FPtState>(Kind, Text);
		else if (Kind == "place_cue_ball_ack") CheckMessage<FPtPlaceCueBallAck>(Kind, Text);
		else if (Kind == "call_shot_ack") CheckMessage<FPtCallShotAck>(Kind, Text);
		else if (Kind == "ack") CheckMessage<FPtAck>(Kind, Text);
		else if (Kind == "hello") CheckMessage<FPtHello>(Kind, Text);
		else if (Kind == "new_game")
			CheckMessage<FPtNewGame>(Kind, Text, {"new_game.three_dimensional", "new_game.cue_collision"});
		else if (Kind == "place_cue_ball") CheckMessage<FPtPlaceCueBall>(Kind, Text);
		else if (Kind == "call_shot") CheckMessage<FPtCallShot>(Kind, Text);
		else if (Kind == "shoot") CheckMessage<FPtShoot>(Kind, Text);
		else if (Kind == "replay") CheckMessage<FPtReplay>(Kind, Text);
		else if (Kind == "frames") CheckMessage<FPtFrames>(Kind, Text);
		else
		{
			MiniTest::Fail(__FILE__, __LINE__, "no struct for message kind " + Kind);
		}
	}
	std::printf("    %d messages\n", Checked);
	for (const std::string& Field : NotYetInTheDraftsSeen)
	{
		std::printf("    not yet in the drafts: %s\n", Field.c_str());
	}
	PT_EXPECT(Checked == 17);
}

PT_FIXTURE_TEST(ShotHeaderFromPtserverMatchesItsFrame)
{
	// The events and duration of the example shot, and its trajectory frame, agree.
	const std::filesystem::path Dir(MiniTest::Current().FixtureDir);
	std::ifstream File(Dir / "messages.txt", std::ios::binary);
	std::string Line;
	while (std::getline(File, Line) && Line.rfind("shot ", 0) != 0)
	{
	}
	PT_REQUIRE(Line.rfind("shot ", 0) == 0);
	FPtIncoming Incoming;
	FString Error;
	FPtShot Shot;
	PT_REQUIRE(PtProtocol::Parse(Wide(Line.substr(5)), Incoming, Error));
	PT_REQUIRE(PtProtocol::ReadBody(Incoming, Shot, Error));
	PT_EXPECT(Incoming.Envelope.BinaryFollows == 1);
	PT_EXPECT(Incoming.Envelope.Re.IsSet() && Incoming.Envelope.Re.GetValue() == 5);
	PT_EXPECT(Shot.Header.Events.Num() > 2);
	PT_EXPECT(Shot.Header.Events[1].Type == FString(TEXT("stick_ball")));
	PT_EXPECT(Shot.Result.Potted.Num() == 2 && !Shot.Result.bLegal && !Shot.Result.Winner.IsSet());

	const std::vector<std::uint8_t> Bytes = ReadBytes(Dir / "example.pttr");
	FPtTrajectory Trajectory;
	PT_REQUIRE(FPtTrajectory::Parse(TConstArrayView<uint8>(Bytes.data(), static_cast<int32>(Bytes.size())), Trajectory, Error));
	PT_EXPECT_NEAR(Trajectory.GetNominalDt(), Shot.Header.Dt, 1e-8);
	// Pocket drops may run past the last event (CONTRACT.md 4.2, 4.3), never end before
	// it; the example shot pots two balls, whose falls take about 0.15 s
	PT_EXPECT(Trajectory.GetEndTime() >= Shot.Header.Duration - 1e-6); // float32 in the frame
	PT_EXPECT(Trajectory.GetEndTime() <= Shot.Header.Duration + 0.5);
}

PT_TEST(EnvelopeFollowsProtocolDecode)
{
	PT_EXPECT_CONTAINS(ReadError("not json"), "not JSON");
	PT_EXPECT_CONTAINS(ReadError("[1, 2]"), "must be a JSON object");
	PT_EXPECT_CONTAINS(ReadError("{\"id\": 1}"), "missing field 'type'");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"\"}"), "non-empty string 'type'");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": 3}"), "field 'type' must be a string");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"shoot\", \"id\": -1}"), "'id' must be a non-negative integer");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"shoot\", \"id\": 1.5}"), "field 'id' must be an integer");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"shoot\", \"id\": true}"), "field 'id' must be an integer");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"shoot\", \"id\": null}"), "missing field 'id'");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"shoot\", \"re\": \"2\"}"), "field 're' must be an integer");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"shoot\", \"binary_follows\": -2}"), "must be a non-negative integer");
	PT_EXPECT_CONTAINS(ReadError("{\"type\": \"shoot\", \"more\": 1}"), "field 'more' must be a boolean");

	FPtIncoming Incoming;
	FString Error;
	PT_REQUIRE(PtProtocol::Parse(Wide("{\"type\":\"frames\",\"re\":4,\"binary_follows\":3,\"more\":true,\"count\":3}"),
		Incoming, Error));
	PT_EXPECT(Incoming.Envelope.Type == FString(TEXT("frames")));
	PT_EXPECT(!Incoming.Envelope.Id.IsSet() && Incoming.Envelope.Re.GetValue() == 4);
	PT_EXPECT(Incoming.Envelope.BinaryFollows == 3 && Incoming.Envelope.bMore);
}

PT_TEST(FieldsAreStrictlyTyped)
{
	const std::string Good = "{\"type\":\"shoot\",\"id\":5,\"V0\":2,\"phi\":90,\"theta\":0,\"a\":0,\"b\":0";
	PT_EXPECT_CONTAINS(ReadError(Good + ",\"cue_ball\":null}"), "(no error)");
	PT_EXPECT_CONTAINS(ReadError(Good + ",\"unknown_field\":[1,{}]}"), "(no error)"); // ignored
	PT_EXPECT_CONTAINS(ReadError("{\"type\":\"shoot\",\"V0\":true,\"phi\":0,\"theta\":0,\"a\":0,\"b\":0}"),
		"field 'V0' must be a number");
	PT_EXPECT_CONTAINS(ReadError("{\"type\":\"shoot\",\"V0\":\"2\",\"phi\":0,\"theta\":0,\"a\":0,\"b\":0}"),
		"field 'V0' must be a number");
	PT_EXPECT_CONTAINS(ReadError("{\"type\":\"shoot\",\"V0\":2,\"theta\":0,\"a\":0,\"b\":0}"), "missing field 'phi'");
	PT_EXPECT_CONTAINS(ReadError(Good + ",\"cue_ball\":7}"), "field 'cue_ball' must be a string or null");

	FPtIncoming Incoming;
	FString Error;
	FPtShoot Shoot;
	PT_REQUIRE(PtProtocol::Parse(Wide(Good + ",\"cue_ball\":\"white\"}"), Incoming, Error));
	PT_REQUIRE(PtProtocol::ReadBody(Incoming, Shoot, Error));
	PT_EXPECT(Shoot.V0 == 2.0 && Shoot.Phi == 90.0);
	PT_EXPECT(Shoot.CueBall.IsSet() && Shoot.CueBall.GetValue() == FString(TEXT("white")));
}

PT_TEST(NestedErrorsSayWhere)
{
	FPtIncoming Incoming;
	FString Error;
	PT_REQUIRE(PtProtocol::Parse(
		Wide("{\"type\":\"show\",\"id\":1,\"title\":\"t\",\"parallel\":false,\"shots\":[{\"index\":0,\"dt\":0.01,"
			 "\"duration\":1,\"events\":[{\"time\":0,\"type\":\"none\",\"agents\":[{\"id\":\"a\"}]}]}]}"),
		Incoming, Error));
	FPtShow Show;
	PT_EXPECT(!PtProtocol::ReadBody(Incoming, Show, Error));
	PT_EXPECT_CONTAINS(Narrow(Error), "in 'shots', item 0: in 'events', item 0: in 'agents', item 0: missing field 'type'");

	FPtPlaceCueBall Place;
	PT_REQUIRE(PtProtocol::Parse(Wide("{\"type\":\"place_cue_ball\",\"id\":3,\"pos\":[0.5]}"), Incoming, Error));
	PT_EXPECT(!PtProtocol::ReadBody(Incoming, Place, Error));
	PT_EXPECT_CONTAINS(Narrow(Error), "field 'pos' must have 2 numbers, got 1");
}

PT_TEST(SerializeRefusesNonFiniteNumbers)
{
	FPtShoot Shoot;
	Shoot.V0 = std::nan("");
	FString Text, Error;
	PT_EXPECT(!PtProtocol::Serialize(PtProtocol::BuildRequest(Shoot, 1), Text, Error));
	PT_EXPECT_CONTAINS(Narrow(Error), "NaN or infinite");
	Shoot.V0 = 2.0;
	Shoot.CueBall = FString(TEXT("cue"));
	PT_EXPECT(PtProtocol::Serialize(PtProtocol::BuildRequest(Shoot, 1), Text, Error));
}

PT_TEST(IntegersHaveNoFraction)
{
	// ptserver refuses "id": 1.0. With the stand-in writer (%.17g) this holds; in Unreal
	// it must be checked again with TJsonWriter (PtJson::Integer).
	FPtReplay Replay;
	Replay.ShotIndex = 3;
	FString Text, Error;
	PT_REQUIRE(PtProtocol::Serialize(PtProtocol::BuildRequest(Replay, 7), Text, Error));
	PT_EXPECT(Narrow(Text) == "{\"type\":\"replay\",\"id\":7,\"shot_index\":3}");
}

PT_FIXTURE_TEST(TrajectoryBridgeMatchesCore)
{
	const std::vector<std::uint8_t> Bytes =
		ReadBytes(std::filesystem::path(MiniTest::Current().FixtureDir) / "nineball_break.pttr");
	FPtTrajectory Trajectory;
	FString Error;
	PT_REQUIRE(FPtTrajectory::Parse(TConstArrayView<uint8>(Bytes.data(), static_cast<int32>(Bytes.size())), Trajectory, Error));
	const PoolToolCore::Trajectory& Core = Trajectory.GetCore();
	PT_REQUIRE(Trajectory.NumBalls() == 10);
	PT_EXPECT(Trajectory.FindBall(TEXT("cue")) == static_cast<int32>(Core.FindBallIndex("cue")));
	PT_EXPECT(Trajectory.FindBall(TEXT("nope")) == INDEX_NONE);
	PT_EXPECT(Trajectory.GetBallId(99).IsEmpty());
	PT_EXPECT(!Trajectory.Sample(99, 0.0).bVisible);

	TArray<FPtBallPose> Poses;
	for (const double Time : {-1.0, 0.0, 0.123, 1.0, 4.56, Trajectory.GetEndTime(), 100.0})
	{
		Trajectory.SampleAll(Time, Poses);
		PT_REQUIRE(Poses.Num() == 10);
		for (int32 Index = 0; Index < Poses.Num(); ++Index)
		{
			const PoolToolCore::UePose Expected = PoolToolCore::SampleBallUnreal(Core.Balls[static_cast<std::size_t>(Index)], Time);
			PT_EXPECT(Poses[Index].Location.X == Expected.Location.X && Poses[Index].Location.Y == Expected.Location.Y &&
				Poses[Index].Location.Z == Expected.Location.Z);
			PT_EXPECT(Poses[Index].Rotation.X == Expected.Rotation.X && Poses[Index].Rotation.W == Expected.Rotation.W);
			PT_EXPECT(Poses[Index].bVisible == Expected.Visible);
		}
	}

	std::vector<std::uint8_t> Broken = Bytes;
	Broken[0] = 'X';
	PT_EXPECT(!FPtTrajectory::Parse(TConstArrayView<uint8>(Broken.data(), static_cast<int32>(Broken.size())), Trajectory, Error));
	PT_EXPECT_CONTAINS(Narrow(Error), "not a trajectory frame: magic 'XTTR'");
	PT_EXPECT(Trajectory.NumBalls() == 0);
}

PT_TEST(ImageBridgePacksFColor)
{
	TArray<FColor> Pixels;
	Pixels.Add(FColor(255, 0, 0));
	Pixels.Add(FColor(0, 255, 0));
	Pixels.Add(FColor(0, 0, 255));
	Pixels.Add(FColor(10, 20, 30, 0));
	TArray<uint8> Bytes;
	FString Error;
	PT_REQUIRE(PtImageFrame::Encode(Pixels, 2, 2, 7, false, Bytes, Error));
	const auto Rgb = PoolToolCore::ParseImageFrame(std::span<const std::uint8_t>(Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())));
	PT_REQUIRE(Rgb.Ok());
	PT_EXPECT(Rgb.Value.Index == 7 && Rgb.Value.Channels == 3 && Rgb.Value.Width == 2 && Rgb.Value.Height == 2);
	PT_EXPECT((Rgb.Value.Pixels == std::vector<std::uint8_t>{255, 0, 0, 0, 255, 0, 0, 0, 255, 10, 20, 30}));

	PT_REQUIRE(PtImageFrame::Encode(Pixels, 2, 2, 8, true, Bytes, Error));
	const auto Gray = PoolToolCore::ParseImageFrame(std::span<const std::uint8_t>(Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())));
	PT_REQUIRE(Gray.Ok());
	PT_EXPECT((Gray.Value.Pixels == std::vector<std::uint8_t>{76, 150, 29, PoolToolCore::Luma(10, 20, 30)}));

	PT_EXPECT(!PtImageFrame::Encode(Pixels, 3, 2, 0, false, Bytes, Error));
	PT_EXPECT_CONTAINS(Narrow(Error), "cannot come from 4 pixels");
}

PT_TEST(UnitsBridgeMatchesCore)
{
	const PoolToolCore::PtVector Position{0.25, 1.5, 0.028575};
	const FVector Location = PtUnits::ToUnrealLocation(Position);
	PT_EXPECT_NEAR(Location.X, 150.0, 1e-12);
	PT_EXPECT_NEAR(Location.Y, 25.0, 1e-12);
	PT_EXPECT_NEAR(Location.Z, 2.8575, 1e-12);
	const PoolToolCore::PtVector Back = PtUnits::ToPooltoolPosition(Location);
	PT_EXPECT_NEAR(Back.X, Position.X, 1e-15);
	PT_EXPECT_NEAR(Back.Y, Position.Y, 1e-15);
	const FPtVec2 Point = PtUnits::ToPooltoolTablePoint(FVector(150.0, 25.0, 99.0));
	PT_EXPECT_NEAR(Point.X, 0.25, 1e-15);
	PT_EXPECT_NEAR(Point.Y, 1.5, 1e-15);
	const FVector OnCloth = PtUnits::ToUnrealLocation(Point, 2.8575);
	PT_EXPECT(OnCloth.X == 150.0 && OnCloth.Y == 25.0 && OnCloth.Z == 2.8575);

	const PoolToolCore::PtQuat Rotation{0.8, 0.2, -0.4, 0.4};
	const FQuat Quat = PtUnits::ToUnrealRotation(Rotation);
	PT_EXPECT(Quat.X == 0.4 && Quat.Y == -0.2 && Quat.Z == -0.4 && Quat.W == 0.8);
	const PoolToolCore::PtQuat Again = PtUnits::ToPooltoolRotation(Quat);
	PT_EXPECT(Again.W == Rotation.W && Again.X == Rotation.X && Again.Y == Rotation.Y && Again.Z == Rotation.Z);

	const FQuat Start(0.0, 0.0, std::sin(0.3), std::cos(0.3));
	const FQuat World = PtUnits::WorldRotation(Quat, Start);
	const PoolToolCore::UeQuat Core = PoolToolCore::WorldRotation(
		PoolToolCore::UeQuat{Quat.X, Quat.Y, Quat.Z, Quat.W}, PoolToolCore::UeQuat{Start.X, Start.Y, Start.Z, Start.W});
	PT_EXPECT_NEAR(World.X, Core.X, 1e-15);
	PT_EXPECT_NEAR(World.Y, Core.Y, 1e-15);
	PT_EXPECT_NEAR(World.Z, Core.Z, 1e-15);
	PT_EXPECT_NEAR(World.W, Core.W, 1e-15);

	PT_EXPECT_NEAR(PtUnits::YawFromPhi(0.0), 90.0, 0.0);
	PT_EXPECT_NEAR(PtUnits::PhiFromYaw(-90.0), 180.0, 0.0);
}
