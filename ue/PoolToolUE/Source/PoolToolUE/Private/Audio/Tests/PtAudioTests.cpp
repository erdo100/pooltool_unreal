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
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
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
		// One cue per event here; the thinning has its own test (Audio.Flood).
		const FPtAudioSchedule Schedule = FPtAudioSchedule::Build(Shot, FPtAudioThinning::None());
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
		const FPtAudioSchedule Again = FPtAudioSchedule::Build(Shot, FPtAudioThinning::None());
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtAudioSettingsPersistTest, "PoolToolUE.Audio.SettingsPersist", PtTestFlags)

bool FPtAudioSettingsPersistTest::RunTest(const FString& Parameters)
{
	// Wave E (E3.12): what the settings page saves comes back after a restart, through the
	// same section and keys on both sides; a file of the test's own stands for the game's ini.
	const bool bWasEnabled = PtAudio::IsEnabled();
	const float WasVolume = PtAudio::GetMasterVolume();
	const FString Ini = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/PtAudioTest.ini"));
	IFileManager::Get().Delete(*Ini, false, true, true);
	PtAudio::ReloadForTests(Ini);
	TestTrue(TEXT("no file: sound on"), PtAudio::IsEnabled());
	TestEqual(TEXT("no file: the default volume"), PtAudio::GetMasterVolume(), PtAudio::DefaultMasterVolume);

	PtAudio::SetEnabled(false, true);
	PtAudio::SetMasterVolume(0.3f, true);
	FString Written;
	TestTrue(TEXT("saved to the file"), FFileHelper::LoadFileToString(Written, *Ini));
	TestTrue(TEXT("in its section: ") + Written, Written.Contains(TEXT("[PoolToolAudio]")));

	PtAudio::ReloadForTests(Ini); // a restart: read from the disk
	TestFalse(TEXT("after a restart: sound off"), PtAudio::IsEnabled());
	TestNearlyEqual(TEXT("after a restart: volume 0.3"), PtAudio::GetMasterVolume(), 0.3f, 1e-4f);

	IFileManager::Get().Delete(*Ini, false, true, true);
	PtAudio::ReloadForTests(Ini);
	TestTrue(TEXT("file gone: sound on"), PtAudio::IsEnabled());
	TestEqual(TEXT("file gone: the default volume"), PtAudio::GetMasterVolume(), PtAudio::DefaultMasterVolume);

	PtAudio::ReloadForTests(FString());
	IFileManager::Get().Delete(*Ini, false, true, true);
	PtAudio::SetEnabled(bWasEnabled, false);
	PtAudio::SetMasterVolume(WasVolume, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtAudioFloodTest, "PoolToolUE.Audio.Flood", PtTestFlags)

bool FPtAudioFloodTest::RunTest(const FString& Parameters)
{
	// Wave E: a break scheduled 532 sounds within tenths of a second (balls of the rack touching
	// at a few mm/s, the same contact reported again and again). pool_pot gets such events added:
	// silent contacts, a burst of copies of the real click, a run of cushion contacts.
	FPtShotData Shot;
	FString Error;
	if (!TestTrue(TEXT("pool_pot ") + Error, FPtMockLink::LoadFixtureShot(TEXT("pool_pot"), Shot, Error)))
	{
		return false;
	}
	const FPtEvent* Click = Shot.Header.Events.FindByPredicate([](const FPtEvent& Event) { return Event.Type == TEXT("ball_ball"); });
	const FPtEvent* Drop = Shot.Header.Events.FindByPredicate([](const FPtEvent& Event) { return Event.Type == TEXT("ball_pocket"); });
	if (!TestNotNull(TEXT("a click"), Click) || !TestNotNull(TEXT("a pocket drop"), Drop))
	{
		return false;
	}
	const FPtEvent RealClick = *Click;
	const double ClickTime = RealClick.Time;
	const double DropTime = Drop->Time;
	const double End = Shot.Trajectory->GetEndTime();
	const FPtAudioSchedule Plain = FPtAudioSchedule::Build(Shot);
	TestEqual(TEXT("pool_pot keeps its four sounds"), Plain.GetCues().Num(), 4);

	FPtShotData Flood = Shot;
	TArray<FPtEvent>& Events = Flood.Header.Events;
	// 300 contacts of balls at rest (after the end of the shot: both still).
	for (int32 Index = 0; Index < 300; ++Index)
	{
		FPtEvent Resting = RealClick;
		Resting.Time = End + 0.1 + Index * 1e-4;
		Events.Add(Resting);
	}
	// 20 copies of the real click within 8 ms.
	for (int32 Index = 1; Index <= 20; ++Index)
	{
		FPtEvent Copy = RealClick;
		Copy.Time = ClickTime + Index * 0.0004;
		Events.Add(Copy);
	}
	// The potted ball rolling along a cushion: a contact every 6 ms between the click and the drop.
	FPtEvent Cushion;
	Cushion.Type = TEXT("ball_linear_cushion");
	FPtEventAgent Agent;
	Agent.Type = TEXT("ball");
	Agent.Id = TEXT("1");
	Cushion.Agents.Add(Agent);
	int32 Rolls = 0;
	for (double Time = ClickTime + 0.02; Time < DropTime - 0.02; Time += 0.006)
	{
		Cushion.Time = Time;
		Events.Add(Cushion);
		++Rolls;
	}
	Events.StableSort([](const FPtEvent& A, const FPtEvent& B) { return A.Time < B.Time; });

	const FPtAudioSchedule All = FPtAudioSchedule::Build(Flood, FPtAudioThinning::None());
	const FPtAudioSchedule Thinned = FPtAudioSchedule::Build(Flood);
	TestEqual(TEXT("every event a sound without thinning"), All.GetCues().Num(), 4 + 300 + 20 + Rolls);
	TestEqual(TEXT("the count before thinning is logged"), Thinned.GetUnthinnedCount(), 4 + 300 + 20 + Rolls);
	AddInfo(FString::Printf(TEXT("flood: %d sounds without thinning, %d with"), All.GetCues().Num(), Thinned.GetCues().Num()));

	const FPtAudioThinning Rules;
	TArray<double> Clicks;
	int32 BallBall = 0;
	int32 Cushions = 0;
	for (const FPtSoundCue& Cue : Thinned.GetCues())
	{
		if (Cue.Kind == EPtSoundKind::BallBall)
		{
			++BallBall;
			TestTrue(TEXT("no click of balls at rest"), Cue.Speed >= Rules.MinBallBallSpeed);
		}
		if (Cue.Kind == EPtSoundKind::Cushion)
		{
			++Cushions;
		}
		if (Cue.Kind == EPtSoundKind::BallBall || Cue.Kind == EPtSoundKind::Cushion)
		{
			Clicks.Add(Cue.Time);
		}
	}
	TestEqual(TEXT("the burst is one click"), BallBall, 1);
	const FPtSoundCue* Kept = Thinned.GetCues().FindByPredicate([](const FPtSoundCue& Cue) { return Cue.Kind == EPtSoundKind::BallBall; });
	const FPtSoundCue* Original = Plain.GetCues().FindByPredicate([](const FPtSoundCue& Cue) { return Cue.Kind == EPtSoundKind::BallBall; });
	if (Kept != nullptr && Original != nullptr)
	{
		TestNearlyEqual(TEXT("at the first click's time"), Kept->Time, Original->Time, 1e-9);
		TestTrue(TEXT("as loud as the loudest of the burst"), Kept->Volume >= Original->Volume);
	}
	TestTrue(FString::Printf(TEXT("the rolling contacts are thinned (%d of %d)"), Cushions, Rolls), Cushions > 0 && Cushions < Rolls);
	for (int32 Index = 0; Index < Clicks.Num(); ++Index)
	{
		int32 InWindow = 0;
		for (int32 Other = Index; Other < Clicks.Num() && Clicks[Other] < Clicks[Index] + Rules.WindowSeconds; ++Other)
		{
			++InWindow;
		}
		TestTrue(TEXT("at most MaxPerWindow clicks per window"), InWindow <= Rules.MaxPerWindow);
	}
	TestTrue(TEXT("strike and pocket sounds stay"),
		Thinned.GetCues().FilterByPredicate([](const FPtSoundCue& Cue)
		{
			return Cue.Kind == EPtSoundKind::CueStrike || Cue.Kind == EPtSoundKind::PocketDrop || Cue.Kind == EPtSoundKind::PocketBottom;
		}).Num() == 3);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
