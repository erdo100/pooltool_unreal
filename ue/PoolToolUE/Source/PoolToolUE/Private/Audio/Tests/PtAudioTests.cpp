// Audio tests (owner: D3). Headless: no audio device, nothing is played; every cue that
// would sound goes through UPtAudioSubsystem::OnSoundCue, which the tests listen to.
//
//   PoolToolUE.Audio.Schedule   every golden shot: the schedule against the shot's events
//                               (kinds, times, order, volumes, places), and pool_pot in detail
//   PoolToolUE.Audio.Playback   the sounds in step with the player: once each, in order, on
//                               time; pause, speed, seek and rewind; the off switch and the
//                               master volume; the rolling level; stop
//   PoolToolUE.Audio.Settings   defaults, clamping and the effective volume

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/PtAudioSchedule.h"
#include "Audio/PtAudioSettings.h"
#include "Audio/PtAudioSubsystem.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "Mock/PtMockLink.h"
#include "Sound/SoundWave.h"
#include "Playback/PtPlaybackSubsystem.h"

namespace PtAudioTestDetail
{
	/** What the schedule must hold for these events: how many cues of each kind. */
	TMap<EPtSoundKind, int32> ExpectedCounts(const FPtShotHeader& Header)
	{
		TMap<EPtSoundKind, int32> Counts;
		for (const FPtEvent& Event : Header.Events)
		{
			if (Event.Type == TEXT("stick_ball"))
			{
				Counts.FindOrAdd(EPtSoundKind::CueStrike)++;
			}
			else if (Event.Type == TEXT("ball_ball"))
			{
				Counts.FindOrAdd(EPtSoundKind::BallBall)++;
			}
			else if (Event.Type == TEXT("ball_linear_cushion") || Event.Type == TEXT("ball_circular_cushion"))
			{
				Counts.FindOrAdd(EPtSoundKind::Cushion)++;
			}
			else if (Event.Type == TEXT("ball_pocket"))
			{
				Counts.FindOrAdd(EPtSoundKind::PocketDrop)++;
				Counts.FindOrAdd(EPtSoundKind::PocketBottom)++;
			}
			else if (Event.Type == TEXT("ball_table"))
			{
				Counts.FindOrAdd(EPtSoundKind::ClothLand)++;
			}
		}
		return Counts;
	}

	/** One cue as it sounded, and the playback time then. */
	struct FSounded
	{
		double PlayTime = 0.0;
		FPtSoundCue Cue;
		float Volume = 0.0f;
	};

	/** Saves the audio settings and puts them back. */
	struct FSettingsGuard
	{
		const bool bEnabled = PtAudio::IsEnabled();
		const float Volume = PtAudio::GetMasterVolume();
		FSettingsGuard()
		{
			PtAudio::SetEnabled(true, false);
			PtAudio::SetMasterVolume(1.0f, false);
		}
		~FSettingsGuard()
		{
			PtAudio::SetEnabled(bEnabled, false);
			PtAudio::SetMasterVolume(Volume, false);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtAudioScheduleTest, "PoolToolUE.Audio.Schedule", PtTestFlags)

bool FPtAudioScheduleTest::RunTest(const FString& Parameters)
{
	using namespace PtAudioTestDetail;
	const TArray<FString> Names = PtTest::GoldenShotNames();
	if (!TestTrue(TEXT("golden shots found"), Names.Num() >= 4))
	{
		return false;
	}
	for (const FString& Name : Names)
	{
		FPtShotData Shot;
		FString Error;
		if (!TestTrue(Name + TEXT(" loads ") + Error, FPtMockLink::LoadFixtureShot(Name, Shot, Error)))
		{
			continue;
		}
		const FPtAudioSchedule Schedule = FPtAudioSchedule::Build(Shot);
		const TArray<FPtSoundCue>& Cues = Schedule.GetCues();

		TMap<EPtSoundKind, int32> Counts;
		double Last = -1.0;
		for (const FPtSoundCue& Cue : Cues)
		{
			Counts.FindOrAdd(Cue.Kind)++;
			TestTrue(Name + TEXT(" sorted"), Cue.Time >= Last);
			Last = Cue.Time;
			TestTrue(Name + TEXT(" volume in 0..1"), Cue.Volume >= 0.0f && Cue.Volume <= 1.0f);
			TestTrue(Name + TEXT(" pitch near 1"), Cue.Pitch >= 0.96f && Cue.Pitch <= 1.04f);
			TestTrue(Name + TEXT(" place finite and on the table"), Cue.Location.ContainsNaN() == false && Cue.Location.GetAbsMax() < 1000.0);
			TestTrue(Name + TEXT(" event index valid"), Shot.Header.Events.IsValidIndex(Cue.EventIndex));
			if (Shot.Header.Events.IsValidIndex(Cue.EventIndex))
			{
				const double Delay = Cue.Kind == EPtSoundKind::PocketBottom ? PtAudio::PocketFallSeconds : 0.0;
				TestNearlyEqual(Name + TEXT(" cue time is the event's"), Cue.Time, Shot.Header.Events[Cue.EventIndex].Time + Delay, 1e-9);
			}
		}
		const TMap<EPtSoundKind, int32> Expected = ExpectedCounts(Shot.Header);
		for (const TPair<EPtSoundKind, int32>& Pair : Expected)
		{
			TestEqual(Name + TEXT(" ") + PtAudio::ToString(Pair.Key) + TEXT(" count"), Counts.FindRef(Pair.Key), Pair.Value);
		}
		TestEqual(Name + TEXT(" no other kind"), Counts.Num(), Expected.Num());

		// The same shot always sounds the same.
		const FPtAudioSchedule Again = FPtAudioSchedule::Build(Shot);
		bool bSame = Again.GetCues().Num() == Cues.Num();
		for (int32 Index = 0; bSame && Index < Cues.Num(); ++Index)
		{
			bSame = Cues[Index].Time == Again.GetCues()[Index].Time && Cues[Index].Volume == Again.GetCues()[Index].Volume
				&& Cues[Index].Pitch == Again.GetCues()[Index].Pitch;
		}
		TestTrue(Name + TEXT(" deterministic"), bSame);
	}

	// pool_pot in detail: the cue strikes the 1 ball, which is potted in the lower-left pocket.
	FPtShotData Pot;
	FString Error;
	if (TestTrue(TEXT("pool_pot ") + Error, FPtMockLink::LoadFixtureShot(TEXT("pool_pot"), Pot, Error)))
	{
		const FPtAudioSchedule PotSchedule = FPtAudioSchedule::Build(Pot);
		const TArray<FPtSoundCue>& Cues = PotSchedule.GetCues();
		if (TestEqual(TEXT("pool_pot has four sounds"), Cues.Num(), 4))
		{
			TestTrue(TEXT("strike, click, drop, bottom"),
				Cues[0].Kind == EPtSoundKind::CueStrike && Cues[1].Kind == EPtSoundKind::BallBall && Cues[2].Kind == EPtSoundKind::PocketDrop
					&& Cues[3].Kind == EPtSoundKind::PocketBottom);
			TestNearlyEqual(TEXT("strike at 0"), Cues[0].Time, 0.0, 1e-9);
			TestTrue(FString::Printf(TEXT("the cue ball leaves at about 3.8 m/s for V0 = 2.5 (got %.3f)"), Cues[0].Speed), Cues[0].Speed > 3.0f && Cues[0].Speed < 4.5f);
			TestTrue(TEXT("strike is loud"), Cues[0].Volume > 0.7f);
			TestTrue(TEXT("the break of the cue ball hits fast"), Cues[1].Speed > 1.0f);
			TestNearlyEqual(TEXT("bottom 0.15 s after the drop"), Cues[3].Time - Cues[2].Time, PtAudio::PocketFallSeconds, 1e-9);
			TestTrue(TEXT("bottom is quieter than the drop"), Cues[3].Volume < Cues[2].Volume);
			TestTrue(TEXT("drop and bottom are in the same place"), Cues[2].Location.Equals(Cues[3].Location));
			const int32 One = Pot.Trajectory->FindBall(TEXT("1"));
			TestTrue(TEXT("the pocket drop is at the potted ball"), Cues[2].Location.Equals(Pot.Trajectory->Sample(One, Cues[2].Time).Location, 0.01));
		}
	}

	// Louder for faster, never quieter.
	float Previous = -1.0f;
	for (float Speed = 0.0f; Speed <= 6.0f; Speed += 0.25f)
	{
		const float Volume = FPtAudioSchedule::VolumeFromSpeed(Speed, 3.0f, 0.15f);
		TestTrue(TEXT("volume grows with speed"), Volume >= Previous);
		Previous = Volume;
	}
	TestEqual(TEXT("volume at rest is the floor"), FPtAudioSchedule::VolumeFromSpeed(0.0f, 3.0f, 0.15f), 0.15f);
	TestEqual(TEXT("volume at full speed is 1"), FPtAudioSchedule::VolumeFromSpeed(9.0f, 3.0f, 0.15f), 1.0f);

	// No shot, no sounds.
	TestTrue(TEXT("an empty shot has no sounds"), FPtAudioSchedule::Build(FPtShotData()).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtAudioPlaybackTest, "PoolToolUE.Audio.Playback", PtTestFlags)

bool FPtAudioPlaybackTest::RunTest(const FString& Parameters)
{
	using namespace PtAudioTestDetail;
	FSettingsGuard Guard;
	FPtShotData Shot;
	FString Error;
	if (!TestTrue(TEXT("pool_pot ") + Error, FPtMockLink::LoadFixtureShot(TEXT("pool_pot"), Shot, Error)))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtPlaybackSubsystem* Playback = World->GetSubsystem<UPtPlaybackSubsystem>();
	UPtAudioSubsystem* Audio = World->GetSubsystem<UPtAudioSubsystem>();
	if (!TestTrue(TEXT("both subsystems exist"), Playback != nullptr && Audio != nullptr))
	{
		return false;
	}
	TArray<FSounded> Sounded;
	Audio->OnSoundCue.AddLambda([&Sounded, Playback](const FPtSoundCue& Cue, float Volume)
		{
			FSounded& Entry = Sounded.AddDefaulted_GetRef();
			Entry.PlayTime = Playback->GetTime();
			Entry.Cue = Cue;
			Entry.Volume = Volume;
		});
	constexpr float Dt = 1.0f / 60.0f;
	auto TickUntil = [&](double PlayTime)
	{
		for (int32 Frame = 0; Frame < 100000 && Playback->GetTime() < PlayTime && !Playback->IsFinished(); ++Frame)
		{
			TestWorld.Tick(Dt);
		}
	};
	auto Kinds = [&Sounded]()
	{
		FString Text;
		for (const FSounded& Entry : Sounded)
		{
			Text += FString(PtAudio::ToString(Entry.Cue.Kind)) + TEXT(" ");
		}
		return Text.TrimEnd();
	};

	// Nothing plays before a shot.
	TestFalse(TEXT("no shot, no schedule"), Audio->HasShot());
	TestWorld.Tick(Dt);
	TestEqual(TEXT("nothing sounded"), Sounded.Num(), 0);

	// A whole shot: each sound once, in order, when its time comes.
	Playback->Play(Shot);
	TestTrue(TEXT("Play gives the audio subsystem the shot"), Audio->HasShot());
	TestEqual(TEXT("four sounds scheduled"), Audio->GetSchedule().GetCues().Num(), 4);
	TickUntil(0.5);
	TestEqual(TEXT("strike, click, drop, bottom"), Kinds(), TEXT("CueStrike BallBall PocketDrop PocketBottom"));
	for (const FSounded& Entry : Sounded)
	{
		TestTrue(TEXT("never early"), Entry.PlayTime >= Entry.Cue.Time);
		TestTrue(TEXT("at most two frames late"), Entry.PlayTime < Entry.Cue.Time + 2.0 * Dt + 1e-9);
		TestEqual(TEXT("full volume at master 1"), Entry.Volume, Entry.Cue.Volume);
	}
	TickUntil(1e9);
	TestEqual(TEXT("nothing more until the end"), Sounded.Num(), 4);
	TestEqual(TEXT("counted"), Audio->GetNumSounded(), 4);
	TestEqual(TEXT("silent when finished"), Audio->GetRollLevel(), 0.0f);

	// Pause: time stands, so does the sound; resuming goes on, nothing doubled or lost.
	Sounded.Reset();
	Playback->Play(Shot);
	TickUntil(0.1);
	TestEqual(TEXT("only the strike so far"), Kinds(), TEXT("CueStrike"));
	Playback->SetPaused(true);
	const double PausedAt = Playback->GetTime();
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		TestWorld.Tick(Dt);
	}
	TestEqual(TEXT("two paused seconds: still only the strike"), Sounded.Num(), 1);
	TestEqual(TEXT("time did not move"), Playback->GetTime(), PausedAt);
	TestEqual(TEXT("paused: no rolling"), Audio->GetRollLevel(), 0.0f);
	Playback->SetPaused(false);
	TickUntil(0.5);
	TestEqual(TEXT("after resuming: all four, once"), Kinds(), TEXT("CueStrike BallBall PocketDrop PocketBottom"));

	// Speed: the same sounds at the same playback times, in fewer frames.
	Sounded.Reset();
	Playback->SetSpeed(2.0);
	Playback->Play(Shot);
	TickUntil(0.5);
	TestEqual(TEXT("double speed: all four, once"), Kinds(), TEXT("CueStrike BallBall PocketDrop PocketBottom"));
	for (const FSounded& Entry : Sounded)
	{
		TestTrue(TEXT("double speed: on time (two frames of 2 x 1/60 s)"), Entry.PlayTime >= Entry.Cue.Time && Entry.PlayTime < Entry.Cue.Time + 4.0 * Dt + 1e-9);
	}
	Sounded.Reset();
	Playback->SetSpeed(0.25);
	Playback->Play(Shot);
	TickUntil(0.5);
	TestEqual(TEXT("quarter speed: all four, once"), Kinds(), TEXT("CueStrike BallBall PocketDrop PocketBottom"));
	Playback->SetSpeed(1.0);

	// Seek: what is jumped over is silent; rewinding brings the strike back.
	Sounded.Reset();
	Playback->Play(Shot);
	TickUntil(0.1);
	TestEqual(TEXT("before the seek: the strike"), Sounded.Num(), 1);
	Playback->Seek(0.5);
	TestWorld.Tick(Dt);
	TestEqual(TEXT("forward over three sounds: silent"), Sounded.Num(), 1);
	TickUntil(0.7);
	TestEqual(TEXT("and nothing late"), Sounded.Num(), 1);
	Playback->Rewind();
	TestWorld.Tick(Dt);
	TestEqual(TEXT("rewind: the strike again"), Kinds(), TEXT("CueStrike CueStrike"));
	TickUntil(0.2);
	TestEqual(TEXT("and the click again"), Kinds(), TEXT("CueStrike CueStrike BallBall"));
	Playback->Seek(0.10);
	TestWorld.Tick(Dt);
	TestEqual(TEXT("back to 0.10: silent"), Sounded.Num(), 3);
	TickUntil(0.2);
	TestEqual(TEXT("then the click once more as time passes 0.137"), Kinds(), TEXT("CueStrike CueStrike BallBall BallBall"));

	// Sounds off, and the master volume.
	Sounded.Reset();
	PtAudio::SetEnabled(false, false);
	Playback->Play(Shot);
	TickUntil(0.5);
	TestEqual(TEXT("off: the schedule still runs"), Sounded.Num(), 4);
	for (const FSounded& Entry : Sounded)
	{
		TestEqual(TEXT("off: volume 0"), Entry.Volume, 0.0f);
	}
	PtAudio::SetEnabled(true, false);
	PtAudio::SetMasterVolume(0.5f, false);
	Sounded.Reset();
	Playback->Play(Shot);
	TickUntil(0.5);
	if (TestEqual(TEXT("on again"), Sounded.Num(), 4))
	{
		for (const FSounded& Entry : Sounded)
		{
			TestNearlyEqual(TEXT("master volume 0.5 halves every sound"), Entry.Volume, 0.5f * Entry.Cue.Volume, 1e-6f);
		}
	}
	PtAudio::SetMasterVolume(1.0f, false);

	// Rolling: audible while balls move, silent paused and at the end.
	Playback->Play(Shot);
	float MaxRoll = 0.0f;
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		TestWorld.Tick(Dt);
		MaxRoll = FMath::Max(MaxRoll, Audio->GetRollLevel());
	}
	TestTrue(TEXT("rolling is audible while the balls move"), MaxRoll > 0.2f && MaxRoll <= 1.0f);
	Playback->SetPaused(true);
	TestWorld.Tick(Dt);
	TestEqual(TEXT("paused: silent"), Audio->GetRollLevel(), 0.0f);
	Playback->SetPaused(false);
	TickUntil(1e9);
	TestWorld.Tick(Dt);
	TestEqual(TEXT("finished: silent"), Audio->GetRollLevel(), 0.0f);

	// Stop and a playback that is not from Play: no schedule, no sound.
	Playback->Play(Shot);
	TestWorld.Tick(Dt);
	TestTrue(TEXT("a shot is loaded"), Audio->HasShot());
	Playback->Stop();
	TestWorld.Tick(Dt);
	TestFalse(TEXT("stopped: the schedule is gone"), Audio->HasShot());
	FPtPlaybackItem Item;
	Item.Trajectory = Shot.Trajectory;
	Playback->PlayMany({Item});
	Sounded.Reset();
	TickUntil(0.5);
	TestEqual(TEXT("PlayMany is silent"), Sounded.Num(), 0);

	// Frame export steps time by Seek: nothing sounds.
	Playback->Play(Shot);
	Playback->SetAutoAdvance(false);
	Sounded.Reset();
	for (double Time = 0.0; Time < 0.5; Time += 0.01)
	{
		Playback->Seek(Time);
		TestWorld.Tick(Dt);
	}
	TestEqual(TEXT("frame export is silent"), Sounded.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtAudioAssetsTest, "PoolToolUE.Audio.Assets", PtTestFlags)

bool FPtAudioAssetsTest::RunTest(const FString& Parameters)
{
	// The imported sounds, where Content/ has been built (rebuild_assets.ps1); a fresh worktree has none.
	const EPtSoundKind Kinds[] = {EPtSoundKind::CueStrike, EPtSoundKind::BallBall, EPtSoundKind::Cushion, EPtSoundKind::PocketDrop,
		EPtSoundKind::PocketBottom, EPtSoundKind::ClothLand, EPtSoundKind::RollLoop};
	int32 Found = 0;
	for (const EPtSoundKind Kind : Kinds)
	{
		const FString Path = PtAudio::GetAssetPath(Kind);
		if (!FPackageName::DoesPackageExist(Path))
		{
			continue;
		}
		++Found;
		const USoundWave* Wave = LoadObject<USoundWave>(nullptr, *(Path + TEXT(".") + FPackageName::GetShortName(Path)));
		if (TestNotNull(Path + TEXT(" loads"), Wave))
		{
			TestEqual(Path + TEXT(" is mono (placed in the room)"), Wave->NumChannels, 1);
			TestEqual(Path + TEXT(" loops only for the rolling"), Wave->bLooping != 0, Kind == EPtSoundKind::RollLoop);
			TestTrue(Path + TEXT(" is short, except the loop"), Kind == EPtSoundKind::RollLoop ? Wave->Duration > 1.0f : Wave->Duration < 0.5f);
		}
	}
	if (Found != 0)
	{
		TestEqual(TEXT("all seven sounds or none"), Found, 7);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtAudioSettingsTest,"PoolToolUE.Audio.Settings", PtTestFlags)

bool FPtAudioSettingsTest::RunTest(const FString& Parameters)
{
	using namespace PtAudioTestDetail;
	FSettingsGuard Guard;
	PtAudio::SetMasterVolume(7.0f, false);
	TestEqual(TEXT("volume clamps high"), PtAudio::GetMasterVolume(), 1.0f);
	PtAudio::SetMasterVolume(-1.0f, false);
	TestEqual(TEXT("volume clamps low"), PtAudio::GetMasterVolume(), 0.0f);
	PtAudio::SetMasterVolume(0.25f, false);
	TestNearlyEqual(TEXT("effective volume"), PtAudio::EffectiveVolume(0.8f), 0.2f, 1e-6f);
	TestEqual(TEXT("effective volume is capped"), PtAudio::EffectiveVolume(3.0f), 0.25f);
	PtAudio::SetEnabled(false, false);
	TestFalse(TEXT("off"), PtAudio::IsEnabled());
	TestEqual(TEXT("off: no volume at all"), PtAudio::EffectiveVolume(1.0f), 0.0f);
	TestTrue(TEXT("default volume is sensible"), PtAudio::DefaultMasterVolume > 0.0f && PtAudio::DefaultMasterVolume <= 1.0f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
