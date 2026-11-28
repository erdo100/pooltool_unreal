// Owner: C6 (HUD). Tests of the HUD data, the subsystem API and (when Slate is up) the widget.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/UserWidget.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HUD/PtHudModel.h"
#include "HUD/PtHudSubsystem.h"
#include "HUD/PtHudWidget.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FPtState SampleState()
	{
		FPtState State;
		FPtPlayer Ann;
		Ann.Name = TEXT("Ann");
		FPtPlayer Bob;
		Bob.Name = TEXT("Bob");
		State.Players = {Ann, Bob};
		State.ActivePlayer = 1;
		State.Scores.Add(TEXT("Ann"), 3.0);
		State.Scores.Add(TEXT("Bob"), 2.5);
		State.Inning = 4;
		State.ShotNumber = 11;
		for (int32 i = 0; i < 4; ++i)
		{
			FPtBall Ball;
			Ball.Id = FString::FromInt(i);
			Ball.bOnTable = (i != 3);
			State.Balls.Add(Ball);
		}
		State.BallInHand = PtProtocol::BallInHand::BehindLine;
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtHudFormatTest, "PoolToolUE.HUD.Format", PtTestFlags)

bool FPtHudFormatTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("english"), PtHud::FormatEnglish(0.25, 0.4), FString(TEXT("(0.250, 0.400)")));
	TestEqual(TEXT("english negative"), PtHud::FormatEnglish(-0.5, 0.0), FString(TEXT("(-0.500, 0.000)")));
	TestEqual(TEXT("jack"), PtHud::FormatJack(18.0), FString(TEXT("18.00 deg")));
	TestEqual(TEXT("power"), PtHud::FormatPower(2.5), FString(TEXT("2.50 m/s")));
	TestEqual(TEXT("power fraction"), PtHud::PowerFraction(3.5), 0.5f);
	TestEqual(TEXT("power fraction clamps high"), PtHud::PowerFraction(15.0), 1.0f);
	TestEqual(TEXT("power fraction clamps low"), PtHud::PowerFraction(-1.0), 0.0f);
	TestEqual(TEXT("whole score"), PtHud::FormatScore(3.0), FString(TEXT("3")));
	TestEqual(TEXT("fractional score"), PtHud::FormatScore(2.5), FString(TEXT("2.5")));

	TestTrue(TEXT("anywhere"), !PtHud::BallInHandOption(PtProtocol::BallInHand::Anywhere).IsEmpty());
	TestTrue(TEXT("behind line"), !PtHud::BallInHandOption(PtProtocol::BallInHand::BehindLine).IsEmpty());
	TestTrue(TEXT("semicircle"), !PtHud::BallInHandOption(PtProtocol::BallInHand::Semicircle).IsEmpty());
	TestTrue(TEXT("none"), PtHud::BallInHandOption(PtProtocol::BallInHand::None).IsEmpty());

	TArray<FString> Parts;
	TArray<bool> Caps;
	PtHud::SplitKeyCaps(TEXT("Press `s` and stroke"), Parts, Caps);
	TestEqual(TEXT("caps: parts"), Parts.Num(), 3);
	if (Parts.Num() == 3)
	{
		TestEqual(TEXT("caps: middle"), Parts[1], FString(TEXT("s")));
		TestTrue(TEXT("caps: middle is a cap"), Caps[1]);
		TestFalse(TEXT("caps: first is text"), Caps[0]);
	}
	PtHud::SplitKeyCaps(TEXT("open `cap"), Parts, Caps);
	TestEqual(TEXT("unclosed cap: parts"), Parts.Num(), 2);
	TestFalse(TEXT("unclosed cap is plain text"), Parts.Num() == 2 && Caps[1]);

	TestTrue(TEXT("help has sections"), PtHud::HelpSections().Num() >= 5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtHudLogClassTest, "PoolToolUE.HUD.LogClass", PtTestFlags)

bool FPtHudLogClassTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("foul"), PtHud::ClassifyLogLine(TEXT("Illegal shot! The cue ball missed.")) == EPtHudLogKind::Foul);
	TestTrue(TEXT("scratch"), PtHud::ClassifyLogLine(TEXT("Scratch: the cue ball was pocketed.")) == EPtHudLogKind::Foul);
	TestTrue(TEXT("up"), PtHud::ClassifyLogLine(TEXT("Bob is up!")) == EPtHudLogKind::Ok);
	TestTrue(TEXT("over"), PtHud::ClassifyLogLine(TEXT("Game over! Ann wins!")) == EPtHudLogKind::Ok);
	TestTrue(TEXT("info"), PtHud::ClassifyLogLine(TEXT("Player 2 must hit the 1 ball first.")) == EPtHudLogKind::Info);
	// The three classes differ by symbol and word as well as by colour.
	TestTrue(TEXT("symbols differ"), FCString::Strcmp(PtHud::LogSymbol(EPtHudLogKind::Ok), PtHud::LogSymbol(EPtHudLogKind::Foul)) != 0);
	TestTrue(TEXT("tags differ"), FCString::Strcmp(PtHud::LogTag(EPtHudLogKind::Ok), PtHud::LogTag(EPtHudLogKind::Info)) != 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtHudModelTest, "PoolToolUE.HUD.Model", PtTestFlags)

bool FPtHudModelTest::RunTest(const FString& Parameters)
{
	FPtHudModel Model;
	TestFalse(TEXT("no stats before a state"), Model.ShowPlayerStats());

	Model.SetState(SampleState());
	TestTrue(TEXT("stats after a state"), Model.ShowPlayerStats());
	TestEqual(TEXT("two players"), Model.Players.Num(), 2);
	if (Model.Players.Num() == 2)
	{
		TestFalse(TEXT("Ann is not active"), Model.Players[0].bActive);
		TestTrue(TEXT("Bob is active"), Model.Players[1].bActive);
		TestEqual(TEXT("Ann's score"), Model.Players[0].Score, FString(TEXT("3")));
		TestEqual(TEXT("Bob's score"), Model.Players[1].Score, FString(TEXT("2.5")));
	}
	TestEqual(TEXT("stats line"), Model.StatsLine, FString(TEXT("Inning 4 · Shot 11 · 3 balls on table")));
	TestTrue(TEXT("ball in hand option from the state"), !Model.BallInHandText.IsEmpty());

	// The log keeps the newest ten.
	TArray<FString> Lines;
	for (int32 i = 0; i < 14; ++i)
	{
		Lines.Add(FString::Printf(TEXT("line %d"), i));
	}
	Model.AddLogLines(Lines, 1.0);
	TestEqual(TEXT("log capped"), Model.Log.Num(), PtHud::MaxLogLines);
	TestEqual(TEXT("oldest kept"), Model.Log[0].Text, FString(TEXT("line 4")));
	TestEqual(TEXT("newest last"), Model.Log.Last().Text, FString(TEXT("line 13")));
	Model.AddLogLines({TEXT(""), TEXT("one more")}, 2.0);
	TestEqual(TEXT("empty lines skipped"), Model.Log.Last().Text, FString(TEXT("one more")));
	TestEqual(TEXT("still capped"), Model.Log.Num(), PtHud::MaxLogLines);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtHudSubsystemTest, "PoolToolUE.HUD.Subsystem", PtTestFlags)

bool FPtHudSubsystemTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtHudSubsystem* Hud = TestWorld.Get()->GetSubsystem<UPtHudSubsystem>();
	if (!TestNotNull(TEXT("HUD subsystem"), Hud))
	{
		return false;
	}
	TestNull(TEXT("no widget without a viewport"), Hud->GetWidget());
	TestTrue(TEXT("visible by default"), Hud->IsHudVisible());

	FPtStroke Stroke;
	Stroke.V0 = 4.0;
	Stroke.A = -0.3;
	Stroke.B = 0.2;
	Stroke.ThetaDegrees = 12.0;
	Hud->SetStroke(Stroke);
	TestEqual(TEXT("stroke kept"), Hud->GetModel().Stroke.V0, 4.0);

	// Every element can be hidden alone.
	TestTrue(TEXT("english shown"), Hud->GetModel().ShowEnglish());
	TestTrue(TEXT("jack shown"), Hud->GetModel().ShowJack());
	TestTrue(TEXT("power shown"), Hud->GetModel().ShowPower());
	TestTrue(TEXT("logo shown"), Hud->GetModel().ShowLogo());
	TestTrue(TEXT("help hint shown"), Hud->GetModel().ShowHelpHint());

	FPtHudElements Off;
	Off.bEnglish = false;
	Hud->SetElements(Off);
	TestFalse(TEXT("english hidden"), Hud->GetModel().ShowEnglish());
	TestTrue(TEXT("jack still shown"), Hud->GetModel().ShowJack());
	Off = FPtHudElements();
	Off.bJack = false;
	Hud->SetElements(Off);
	TestFalse(TEXT("jack hidden"), Hud->GetModel().ShowJack());
	TestTrue(TEXT("english back"), Hud->GetModel().ShowEnglish());
	Off = FPtHudElements();
	Off.bPower = false;
	Hud->SetElements(Off);
	TestFalse(TEXT("power hidden"), Hud->GetModel().ShowPower());
	Off = FPtHudElements();
	Off.bLogo = false;
	Hud->SetElements(Off);
	TestFalse(TEXT("logo hidden"), Hud->GetModel().ShowLogo());
	Off = FPtHudElements();
	Off.bHelp = false;
	Hud->SetElements(Off);
	Hud->SetHelpVisible(true);
	TestFalse(TEXT("help element off: no overlay"), Hud->GetModel().ShowHelpOverlay());
	TestFalse(TEXT("help element off: no hint"), Hud->GetModel().ShowHelpHint());
	Hud->SetElements(FPtHudElements());
	TestTrue(TEXT("help overlay"), Hud->GetModel().ShowHelpOverlay());
	TestFalse(TEXT("hint hides while help is shown"), Hud->GetModel().ShowHelpHint());
	Hud->SetHelpVisible(false);

	// Player stats and the log.
	Hud->SetState(SampleState());
	TestTrue(TEXT("stats shown"), Hud->GetModel().ShowPlayerStats());
	Off = FPtHudElements();
	Off.bPlayerStats = false;
	Hud->SetElements(Off);
	TestFalse(TEXT("stats hidden"), Hud->GetModel().ShowPlayerStats());
	Off = FPtHudElements();
	Off.bLog = false;
	Hud->SetElements(Off);
	Hud->AddLogLines({TEXT("Bob is up!")});
	TestFalse(TEXT("log hidden"), Hud->GetModel().ShowLogo() && Hud->GetModel().ShowLog());
	Hud->SetElements(FPtHudElements());
	TestTrue(TEXT("log shown"), Hud->GetModel().ShowLog());

	// Ball in hand, message, the whole HUD.
	TestFalse(TEXT("no ball-in-hand hint yet"), Hud->GetModel().ShowBallInHand());
	Hud->SetBallInHandHint(true);
	TestTrue(TEXT("ball-in-hand hint"), Hud->GetModel().ShowBallInHand());
	TestFalse(TEXT("no message yet"), Hud->GetModel().ShowMessage());
	Hud->SetMessage(TEXT("Game over: Ann wins"));
	TestTrue(TEXT("message"), Hud->GetModel().ShowMessage());
	Hud->SetMessage(TEXT(""));
	TestFalse(TEXT("empty message hides"), Hud->GetModel().ShowMessage());

	Hud->SetMessage(TEXT("again"));
	Hud->SetHudVisible(false);
	TestFalse(TEXT("hidden: invisible"), Hud->IsHudVisible());
	TestFalse(TEXT("hidden: no stats"), Hud->GetModel().ShowPlayerStats());
	TestFalse(TEXT("hidden: no english"), Hud->GetModel().ShowEnglish());
	TestFalse(TEXT("hidden: no log"), Hud->GetModel().ShowLog());
	TestFalse(TEXT("hidden: no ball in hand"), Hud->GetModel().ShowBallInHand());
	TestFalse(TEXT("hidden: no message"), Hud->GetModel().ShowMessage());
	TestFalse(TEXT("hidden: no logo"), Hud->GetModel().ShowLogo());
	Hud->SetHudVisible(true);
	TestTrue(TEXT("shown again"), Hud->GetModel().ShowMessage());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtHudWidgetTest, "PoolToolUE.HUD.Widget", PtTestFlags)

bool FPtHudWidgetTest::RunTest(const FString& Parameters)
{
	// The widget needs Slate; a headless run may not have it (then the data tests above cover
	// the logic and the screenshots the look).
	if (!FSlateApplication::IsInitialized())
	{
		AddWarning(TEXT("skipped: Slate is not initialised, the HUD widget was not built"));
		return true;
	}
	FPtTestWorld TestWorld;
	UPtHudWidget* Widget = CreateWidget<UPtHudWidget>(TestWorld.Get(), UPtHudWidget::StaticClass());
	if (!TestNotNull(TEXT("widget"), Widget))
	{
		return false;
	}
	const TSharedRef<FPtHudModel> Model = MakeShared<FPtHudModel>();
	Model->SetState(SampleState());
	Model->AddLogLines({TEXT("Bob is up!"), TEXT("Scratch: the cue ball was pocketed.")}, 0.0);
	Widget->Init(Model);
	TSharedRef<SWidget> Slate = Widget->TakeWidget();
	TestTrue(TEXT("Slate widget is valid"), Slate->GetType() != NAME_None);
	Model->SetState(SampleState());
	Widget->Refresh();

	// Wave E (E3.14): the widget shows the model's values, read from its text blocks.
	TFunction<void(const TSharedRef<SWidget>&, TArray<FString>&)> Collect = [&Collect](const TSharedRef<SWidget>& Node, TArray<FString>& Out)
	{
		if (Node->GetType() == FName(TEXT("STextBlock")))
		{
			Out.Add(StaticCastSharedRef<STextBlock>(Node)->GetText().ToString());
		}
		FChildren* Children = Node->GetChildren();
		for (int32 Index = 0; Children != nullptr && Index < Children->Num(); ++Index)
		{
			Collect(Children->GetChildAt(Index), Out);
		}
	};
	auto Shows = [&Collect, &Slate](const FString& Wanted)
	{
		TArray<FString> Texts;
		Collect(Slate, Texts);
		return Texts.ContainsByPredicate([&Wanted](const FString& Text) { return Text.Contains(Wanted); });
	};
	auto Count = [&Collect, &Slate](const FString& Wanted)
	{
		TArray<FString> Texts;
		Collect(Slate, Texts);
		return Texts.FilterByPredicate([&Wanted](const FString& Text) { return Text == Wanted; }).Num();
	};
	TestTrue(TEXT("shows Ann"), Count(TEXT("Ann")) > 0);
	TestTrue(TEXT("shows Bob"), Count(TEXT("Bob")) > 0);
	TestTrue(TEXT("shows Ann's score"), Count(TEXT("3")) > 0);
	TestTrue(TEXT("shows Bob's score"), Count(TEXT("2.5")) > 0);
	TestTrue(TEXT("shows the stats line"), Shows(TEXT("Inning 4")));
	TestTrue(TEXT("shows who is to play"), Shows(TEXT("Bob to play")));
	TestTrue(TEXT("shows the log line"), Shows(TEXT("Bob is up!")));
	const int32 SixesBefore = Count(TEXT("6")); // key caps in the help may read "6" too
	FPtState Changed = SampleState();
	Changed.Scores.Add(TEXT("Bob"), 6.0);
	Model->SetState(Changed);
	Widget->Refresh();
	TestEqual(TEXT("the new score is shown"), Count(TEXT("6")), SixesBefore + 1);
	TestEqual(TEXT("the old score is gone"), Count(TEXT("2.5")), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
