// Core tests (owner: the integrator). Protocol v1 (CONTRACT.md 3) through Unreal's own JSON
// reader and writer: every message in ue/fixtures/protocol/messages.txt (mostly recorded
// from a running ptserver) is read by its struct and written back to the same JSON;
// envelope rules, strict field types, nested error paths, NaN refused, integers written
// without a fraction. Ported from A4's smoke tests, which only ran against stand-ins.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PtImageFrame.h"
#include "Core/PtLink.h"
#include "Core/PtProtocol.h"
#include "Mock/PtMockLink.h"
#include "PoolToolCore/ImageFrame.h"

namespace PtProtocolTestDetail
{
	/** Read Text as TBody, write it back with the same envelope, compare with the original. */
	template <class TBody>
	void CheckRoundTrip(FAutomationTestBase& Test, const FString& Kind, const FString& Text, const TArray<FString>& AllowedExtra = {})
	{
		FPtIncoming Incoming;
		FString Error;
		if (!Test.TestTrue(Kind + TEXT(": Parse ") + Error, PtProtocol::Parse(Text, Incoming, Error)))
		{
			return;
		}
		Test.TestEqual(Kind + TEXT(": type"), Incoming.Envelope.Type, FString(TBody::MessageType));
		TBody Body;
		if (!Test.TestTrue(Kind + TEXT(": FromJson ") + Error, PtProtocol::ReadBody(Incoming, Body, Error)))
		{
			return;
		}
		FString Written;
		if (!Test.TestTrue(Kind + TEXT(": Serialize ") + Error, PtProtocol::Serialize(PtProtocol::Build(Body, Incoming.Envelope), Written, Error)))
		{
			return;
		}
		TArray<FString> Problems;
		PtTest::CompareJson(PtTest::ParseJson(Text), PtTest::ParseJson(Written), Kind, AllowedExtra, Problems);
		for (const FString& Problem : Problems)
		{
			Test.AddError(Problem);
		}
	}

	/** The error Parse or reading a shoot body gives, or "(no error)". */
	FString ReadError(const FString& Json)
	{
		FPtIncoming Incoming;
		FString Error;
		if (!PtProtocol::Parse(Json, Incoming, Error))
		{
			return Error;
		}
		FPtShoot Shoot;
		if (!PtProtocol::ReadBody(Incoming, Shoot, Error))
		{
			return Error;
		}
		return TEXT("(no error)");
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtProtocolRoundTripTest, "PoolToolUE.Core.Protocol.RoundTrip", PtTestFlags)

bool FPtProtocolRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace PtProtocolTestDetail;
	TArray<TPair<FString, FString>> Samples;
	if (!TestTrue(TEXT("protocol/messages.txt in ") + PtTest::FixtureDir(), PtTest::ReadProtocolSamples(Samples)))
	{
		return false;
	}
	const TArray<FString> NewGameDefaults = {TEXT("new_game.enforce_rules"), TEXT("new_game.three_dimensional"), TEXT("new_game.cue_collision")};
	TSet<FString> Seen;
	for (const TPair<FString, FString>& Sample : Samples)
	{
		const FString& Kind = Sample.Key;
		const FString& Text = Sample.Value;
		Seen.Add(Kind);
		if (Kind == TEXT("hello")) CheckRoundTrip<FPtHello>(*this, Kind, Text);
		else if (Kind == TEXT("welcome")) CheckRoundTrip<FPtWelcome>(*this, Kind, Text);
		else if (Kind == TEXT("ready")) CheckRoundTrip<FPtReady>(*this, Kind, Text);
		else if (Kind == TEXT("new_game")) CheckRoundTrip<FPtNewGame>(*this, Kind, Text, NewGameDefaults);
		else if (Kind == TEXT("state")) CheckRoundTrip<FPtState>(*this, Kind, Text);
		else if (Kind == TEXT("place_cue_ball")) CheckRoundTrip<FPtPlaceCueBall>(*this, Kind, Text);
		else if (Kind == TEXT("place_cue_ball_ack")) CheckRoundTrip<FPtPlaceCueBallAck>(*this, Kind, Text);
		else if (Kind == TEXT("call_shot")) CheckRoundTrip<FPtCallShot>(*this, Kind, Text);
		else if (Kind == TEXT("call_shot_ack")) CheckRoundTrip<FPtCallShotAck>(*this, Kind, Text);
		else if (Kind == TEXT("shoot")) CheckRoundTrip<FPtShoot>(*this, Kind, Text);
		else if (Kind == TEXT("shot")) CheckRoundTrip<FPtShot>(*this, Kind, Text);
		else if (Kind == TEXT("replay")) CheckRoundTrip<FPtReplay>(*this, Kind, Text);
		else if (Kind == TEXT("show")) CheckRoundTrip<FPtShow>(*this, Kind, Text);
		else if (Kind == TEXT("render_frames")) CheckRoundTrip<FPtRenderFrames>(*this, Kind, Text, {TEXT("render_frames.hud")});
		else if (Kind == TEXT("frames")) CheckRoundTrip<FPtFrames>(*this, Kind, Text);
		else if (Kind == TEXT("ack")) CheckRoundTrip<FPtAck>(*this, Kind, Text);
		else if (Kind == TEXT("error")) CheckRoundTrip<FPtError>(*this, Kind, Text);
		else AddError(TEXT("no struct for message kind ") + Kind);
	}
	// Every message type of CONTRACT.md 3.3 (the two acks with fields counted apart).
	for (const TCHAR* Kind : {TEXT("hello"), TEXT("welcome"), TEXT("ready"), TEXT("new_game"), TEXT("state"), TEXT("place_cue_ball"),
		TEXT("place_cue_ball_ack"), TEXT("call_shot"), TEXT("call_shot_ack"), TEXT("shoot"), TEXT("shot"), TEXT("replay"), TEXT("show"),
		TEXT("render_frames"), TEXT("frames"), TEXT("ack"), TEXT("error")})
	{
		TestTrue(FString::Printf(TEXT("a sample of '%s'"), Kind), Seen.Contains(Kind));
	}
	AddInfo(FString::Printf(TEXT("%d messages of %d kinds read and written back"), Samples.Num(), Seen.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtProtocolOptionalFieldsTest, "PoolToolUE.Core.Protocol.OptionalFields", PtTestFlags)

bool FPtProtocolOptionalFieldsTest::RunTest(const FString& Parameters)
{
	// The fields wave A added are read into the structs, not just carried along.
	TArray<TPair<FString, FString>> Samples;
	PtTest::ReadProtocolSamples(Samples);
	bool bWelcome = false;
	bool bResumedWelcome = false;
	bool bCarom = false;
	bool bCameraUp = false;
	for (const TPair<FString, FString>& Sample : Samples)
	{
		FPtIncoming Incoming;
		FString Error;
		PtProtocol::Parse(Sample.Value, Incoming, Error);
		if (Sample.Key == TEXT("welcome"))
		{
			FPtWelcome Welcome;
			if (PtProtocol::ReadBody(Incoming, Welcome, Error) && Welcome.TableGeometries.IsSet() && Welcome.GameDefaults.IsSet())
			{
				bWelcome = true;
				const FPtTableGeometry* Carom = Welcome.TableGeometries->Find(TEXT("BILLIARD_WIP"));
				if (TestNotNull(TEXT("BILLIARD_WIP geometry"), Carom))
				{
					bCarom = Carom->IsProcedural() && Carom->Carom.IsSet() && Carom->Diamonds.IsSet() && Carom->CushionWidth.IsSet() &&
						Carom->Carom->CushionProfile.Num() >= 3 && Carom->Carom->Cloth.B > 0.0;
				}
				const FPtGameDefaults* ThreeCushion = Welcome.GameDefaults->Find(TEXT("THREECUSHION"));
				TestTrue(TEXT("three-cushion defaults"), ThreeCushion != nullptr && ThreeCushion->TableName == TEXT("BILLIARD_WIP"));
				bResumedWelcome |= Welcome.Resumed.Get(false) && Welcome.Session.IsSet();
			}
		}
		else if (Sample.Key == TEXT("show"))
		{
			FPtShow Show;
			if (PtProtocol::ReadBody(Incoming, Show, Error) && Show.Camera.IsSet())
			{
				bCameraUp |= Show.Camera->Up.IsSet() && Show.Camera->Up->Y == 1.0;
			}
		}
	}
	TestTrue(TEXT("welcome with table_geometries and game_defaults"), bWelcome);
	TestTrue(TEXT("carom table: diamonds, cushion width, carom block"), bCarom);
	TestTrue(TEXT("a resumed welcome with its session"), bResumedWelcome);
	TestTrue(TEXT("camera up"), bCameraUp);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtProtocolEnvelopeTest, "PoolToolUE.Core.Protocol.Envelope", PtTestFlags)

bool FPtProtocolEnvelopeTest::RunTest(const FString& Parameters)
{
	using PtProtocolTestDetail::ReadError;
	TestTrue(TEXT("not JSON"), ReadError(TEXT("not json")).Contains(TEXT("not JSON")));
	TestTrue(TEXT("array"), ReadError(TEXT("[1, 2]")).Contains(TEXT("must be a JSON object")));
	TestTrue(TEXT("no type"), ReadError(TEXT("{\"id\": 1}")).Contains(TEXT("missing field 'type'")));
	TestTrue(TEXT("empty type"), ReadError(TEXT("{\"type\": \"\"}")).Contains(TEXT("non-empty string 'type'")));
	TestTrue(TEXT("numeric type"), ReadError(TEXT("{\"type\": 3}")).Contains(TEXT("field 'type' must be a string")));
	TestTrue(TEXT("negative id"), ReadError(TEXT("{\"type\": \"shoot\", \"id\": -1}")).Contains(TEXT("'id' must be a non-negative integer")));
	TestTrue(TEXT("fractional id"), ReadError(TEXT("{\"type\": \"shoot\", \"id\": 1.5}")).Contains(TEXT("field 'id' must be an integer")));
	TestTrue(TEXT("boolean id"), ReadError(TEXT("{\"type\": \"shoot\", \"id\": true}")).Contains(TEXT("field 'id' must be an integer")));
	TestTrue(TEXT("null id"), ReadError(TEXT("{\"type\": \"shoot\", \"id\": null}")).Contains(TEXT("missing field 'id'")));
	TestTrue(TEXT("string re"), ReadError(TEXT("{\"type\": \"shoot\", \"re\": \"2\"}")).Contains(TEXT("field 're' must be an integer")));
	TestTrue(TEXT("negative binary_follows"), ReadError(TEXT("{\"type\": \"shoot\", \"binary_follows\": -2}")).Contains(TEXT("must be a non-negative integer")));
	TestTrue(TEXT("numeric more"), ReadError(TEXT("{\"type\": \"shoot\", \"more\": 1}")).Contains(TEXT("field 'more' must be a boolean")));

	FPtIncoming Incoming;
	FString Error;
	TestTrue(TEXT("frames envelope"), PtProtocol::Parse(TEXT("{\"type\":\"frames\",\"re\":4,\"binary_follows\":3,\"more\":true,\"count\":3}"), Incoming, Error));
	TestTrue(TEXT("frames envelope fields"), !Incoming.Envelope.Id.IsSet() && Incoming.Envelope.Re.Get(0) == 4 &&
		Incoming.Envelope.BinaryFollows == 3 && Incoming.Envelope.bMore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtProtocolStrictFieldsTest, "PoolToolUE.Core.Protocol.StrictFields", PtTestFlags)

bool FPtProtocolStrictFieldsTest::RunTest(const FString& Parameters)
{
	using PtProtocolTestDetail::ReadError;
	const FString Good = TEXT("{\"type\":\"shoot\",\"id\":5,\"V0\":2,\"phi\":90,\"theta\":0,\"a\":0,\"b\":0");
	TestEqual(TEXT("null cue_ball"), ReadError(Good + TEXT(",\"cue_ball\":null}")), FString(TEXT("(no error)")));
	TestEqual(TEXT("unknown fields ignored"), ReadError(Good + TEXT(",\"unknown_field\":[1,{}]}")), FString(TEXT("(no error)")));
	TestTrue(TEXT("boolean V0"), ReadError(TEXT("{\"type\":\"shoot\",\"V0\":true,\"phi\":0,\"theta\":0,\"a\":0,\"b\":0}")).Contains(TEXT("field 'V0' must be a number")));
	TestTrue(TEXT("string V0"), ReadError(TEXT("{\"type\":\"shoot\",\"V0\":\"2\",\"phi\":0,\"theta\":0,\"a\":0,\"b\":0}")).Contains(TEXT("field 'V0' must be a number")));
	TestTrue(TEXT("missing phi"), ReadError(TEXT("{\"type\":\"shoot\",\"V0\":2,\"theta\":0,\"a\":0,\"b\":0}")).Contains(TEXT("missing field 'phi'")));
	TestTrue(TEXT("numeric cue_ball"), ReadError(Good + TEXT(",\"cue_ball\":7}")).Contains(TEXT("field 'cue_ball' must be a string or null")));

	// Nested errors say where.
	FPtIncoming Incoming;
	FString Error;
	PtProtocol::Parse(TEXT("{\"type\":\"show\",\"id\":1,\"title\":\"t\",\"parallel\":false,\"shots\":[{\"index\":0,\"dt\":0.01,")
		TEXT("\"duration\":1,\"events\":[{\"time\":0,\"type\":\"none\",\"agents\":[{\"id\":\"a\"}]}]}]}"), Incoming, Error);
	FPtShow Show;
	TestFalse(TEXT("agent without type refused"), PtProtocol::ReadBody(Incoming, Show, Error));
	TestTrue(TEXT("nested path: ") + Error, Error.Contains(TEXT("in 'shots', item 0: in 'events', item 0: in 'agents', item 0: missing field 'type'")));
	PtProtocol::Parse(TEXT("{\"type\":\"place_cue_ball\",\"id\":3,\"pos\":[0.5]}"), Incoming, Error);
	FPtPlaceCueBall Place;
	TestFalse(TEXT("short pos refused"), PtProtocol::ReadBody(Incoming, Place, Error));
	TestTrue(TEXT("pos length: ") + Error, Error.Contains(TEXT("field 'pos' must have 2 numbers, got 1")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtProtocolWriterTest, "PoolToolUE.Core.Protocol.Writer", PtTestFlags)

bool FPtProtocolWriterTest::RunTest(const FString& Parameters)
{
	// ptserver refuses "id": 1.0, so integers must be written without a fraction.
	FPtReplay Replay;
	Replay.ShotIndex = 3;
	FString Text;
	FString Error;
	TestTrue(TEXT("serialize replay"), PtProtocol::Serialize(PtProtocol::BuildRequest(Replay, 7), Text, Error));
	TestEqual(TEXT("integers without fraction"), Text, FString(TEXT("{\"type\":\"replay\",\"id\":7,\"shot_index\":3}")));

	// Doubles survive the writer exactly (the round trip test compares them bit for bit too).
	FPtShoot Shoot;
	Shoot.V0 = 0.1;
	Shoot.Phi = 95.123456789012345;
	Shoot.Theta = 1e-7;
	Shoot.A = -0.3333333333333333;
	TestTrue(TEXT("serialize shoot"), PtProtocol::Serialize(PtProtocol::BuildRequest(Shoot, 1), Text, Error));
	FPtIncoming Incoming;
	FPtShoot Back;
	TestTrue(TEXT("read shoot back"), PtProtocol::Parse(Text, Incoming, Error) && PtProtocol::ReadBody(Incoming, Back, Error));
	TestTrue(TEXT("doubles exact: ") + Text, Back.V0 == Shoot.V0 && Back.Phi == Shoot.Phi && Back.Theta == Shoot.Theta && Back.A == Shoot.A);
	TestTrue(TEXT("null cue_ball written"), Text.Contains(TEXT("\"cue_ball\":null")));

	// NaN and infinity are refused on send.
	Shoot.V0 = std::numeric_limits<double>::quiet_NaN();
	TestFalse(TEXT("NaN refused"), PtProtocol::Serialize(PtProtocol::BuildRequest(Shoot, 1), Text, Error));
	TestTrue(TEXT("NaN message"), Error.Contains(TEXT("NaN or infinite")));
	Shoot.V0 = std::numeric_limits<double>::infinity();
	TestFalse(TEXT("infinity refused"), PtProtocol::Serialize(PtProtocol::BuildRequest(Shoot, 1), Text, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTrajectoryBridgeTest, "PoolToolUE.Core.Trajectory.Bridge", PtTestFlags)

bool FPtTrajectoryBridgeTest::RunTest(const FString& Parameters)
{
	// FPtTrajectory gives exactly PoolToolCore's poses, and refuses a broken frame.
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("snooker_pot.pttr"), PtTest::ReadBytes(PtTest::FixtureDir() + TEXT("snooker_pot.pttr"), Bytes)))
	{
		return false;
	}
	FPtTrajectory Trajectory;
	FString Error;
	if (!TestTrue(TEXT("parse ") + Error, FPtTrajectory::Parse(Bytes, Trajectory, Error)))
	{
		return false;
	}
	const PoolToolCore::Trajectory& Core = Trajectory.GetCore();
	TestEqual(TEXT("ball count"), Trajectory.NumBalls(), static_cast<int32>(Core.Balls.size()));
	TestEqual(TEXT("FindBall white"), Trajectory.FindBall(TEXT("white")), static_cast<int32>(Core.FindBallIndex("white")));
	TestEqual(TEXT("FindBall unknown"), Trajectory.FindBall(TEXT("nope")), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("unknown index"), Trajectory.GetBallId(99).IsEmpty() && !Trajectory.Sample(99, 0.0).bVisible);
	TArray<FPtBallPose> Poses;
	for (const double Time : {-1.0, 0.0, 0.123, 1.0, 2.5, Trajectory.GetEndTime(), 100.0})
	{
		Trajectory.SampleAll(Time, Poses);
		for (int32 Index = 0; Index < Poses.Num(); ++Index)
		{
			const PoolToolCore::UePose Expected = PoolToolCore::SampleBallUnreal(Core.Balls[static_cast<std::size_t>(Index)], Time);
			TestTrue(FString::Printf(TEXT("ball %d at %.3f"), Index, Time), Poses[Index].Location.X == Expected.Location.X &&
				Poses[Index].Location.Y == Expected.Location.Y && Poses[Index].Location.Z == Expected.Location.Z &&
				Poses[Index].Rotation.X == Expected.Rotation.X && Poses[Index].Rotation.W == Expected.Rotation.W &&
				Poses[Index].bVisible == Expected.Visible);
		}
	}
	TArray<uint8> Broken = Bytes;
	Broken[0] = 'X';
	TestFalse(TEXT("bad magic refused"), FPtTrajectory::Parse(Broken, Trajectory, Error));
	TestTrue(TEXT("bad magic message: ") + Error, Error.Contains(TEXT("magic 'XTTR'")));
	TestEqual(TEXT("left empty"), Trajectory.NumBalls(), 0);
	TestEqual(TEXT("ExpectedFrameCount, exact multiple"), PtProtocol::ExpectedFrameCount(2.0, 30.0), 61);
	TestEqual(TEXT("ExpectedFrameCount, between"), PtProtocol::ExpectedFrameCount(2.01, 30.0), 61);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtImageFrameTest, "PoolToolUE.Core.ImageFrame", PtTestFlags)

bool FPtImageFrameTest::RunTest(const FString& Parameters)
{
	// FColor is B, G, R, A in memory: the frame must still come out R, G, B.
	TArray<FColor> Pixels = {FColor(255, 0, 0), FColor(0, 255, 0), FColor(0, 0, 255), FColor(10, 20, 30, 0)};
	TArray<uint8> Bytes;
	FString Error;
	TestTrue(TEXT("encode rgb"), PtImageFrame::Encode(Pixels, 2, 2, 7, false, Bytes, Error));
	const PoolToolCore::Result<PoolToolCore::ImageFrame> Rgb = PoolToolCore::ParseImageFrame(std::span<const std::uint8_t>(Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())));
	TestTrue(TEXT("parse rgb"), Rgb.Ok());
	TestTrue(TEXT("rgb header"), Rgb.Value.Index == 7 && Rgb.Value.Channels == 3 && Rgb.Value.Width == 2 && Rgb.Value.Height == 2);
	TestTrue(TEXT("rgb pixels"), Rgb.Value.Pixels == std::vector<std::uint8_t>{255, 0, 0, 0, 255, 0, 0, 0, 255, 10, 20, 30});
	TestTrue(TEXT("encode gray"), PtImageFrame::Encode(Pixels, 2, 2, 8, true, Bytes, Error));
	const PoolToolCore::Result<PoolToolCore::ImageFrame> Gray = PoolToolCore::ParseImageFrame(std::span<const std::uint8_t>(Bytes.GetData(), static_cast<std::size_t>(Bytes.Num())));
	TestTrue(TEXT("gray pixels (pooltool's rgb2gray)"), Gray.Ok() && Gray.Value.Pixels == std::vector<std::uint8_t>{76, 150, 29, PoolToolCore::Luma(10, 20, 30)});
	TestFalse(TEXT("wrong size refused"), PtImageFrame::Encode(Pixels, 3, 2, 0, false, Bytes, Error));
	TestTrue(TEXT("wrong size message"), Error.Contains(TEXT("cannot come from 4 pixels")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
