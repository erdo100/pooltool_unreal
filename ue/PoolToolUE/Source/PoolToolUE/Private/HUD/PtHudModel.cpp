// Owner: C6 (HUD). See PtHudModel.h.

#include "HUD/PtHudModel.h"

namespace
{
	bool ContainsAny(const FString& Lower, std::initializer_list<const TCHAR*> Needles)
	{
		for (const TCHAR* Needle : Needles)
		{
			if (Lower.Contains(Needle))
			{
				return true;
			}
		}
		return false;
	}

	FPtHudHelpSection Section(const TCHAR* Title, std::initializer_list<FPtHudHelpRow> Rows)
	{
		FPtHudHelpSection Result;
		Result.Title = Title;
		Result.Rows = TArray<FPtHudHelpRow>(Rows);
		return Result;
	}
}

EPtHudLogKind PtHud::ClassifyLogLine(const FString& Line)
{
	const FString Lower = Line.ToLower();
	if (ContainsAny(Lower, {TEXT("illegal"), TEXT("foul"), TEXT("scratch"), TEXT("error"), TEXT("failed"),
						  TEXT("lost"), TEXT("not allowed"), TEXT("invalid")}))
	{
		return EPtHudLogKind::Foul;
	}
	if (ContainsAny(Lower, {TEXT("wins"), TEXT("is up"), TEXT("game over"), TEXT("tie game"), TEXT("scores"),
						  TEXT("point")}))
	{
		return EPtHudLogKind::Ok;
	}
	return EPtHudLogKind::Info;
}

FString PtHud::FormatEnglish(double A, double B)
{
	return FString::Printf(TEXT("(%.3f, %.3f)"), A, B);
}

FString PtHud::FormatJack(double ThetaDegrees)
{
	return FString::Printf(TEXT("%.2f deg"), ThetaDegrees);
}

FString PtHud::FormatPower(double V0)
{
	return FString::Printf(TEXT("%.2f m/s"), V0);
}

float PtHud::PowerFraction(double V0)
{
	return static_cast<float>(FMath::Clamp(V0 / PowerBarMax, 0.0, 1.0));
}

FString PtHud::FormatScore(double Score)
{
	if (FMath::IsNearlyEqual(Score, FMath::RoundToDouble(Score), 1e-9))
	{
		return FString::Printf(TEXT("%lld"), static_cast<int64>(FMath::RoundToDouble(Score)));
	}
	return FString::Printf(TEXT("%.1f"), Score);
}

FString PtHud::BallInHandOption(const FString& BallInHand)
{
	if (BallInHand.Equals(PtProtocol::BallInHand::Anywhere, ESearchCase::IgnoreCase))
	{
		return TEXT("Anywhere on the table.");
	}
	if (BallInHand.Equals(PtProtocol::BallInHand::BehindLine, ESearchCase::IgnoreCase))
	{
		return TEXT("Behind the head string.");
	}
	if (BallInHand.Equals(PtProtocol::BallInHand::Semicircle, ESearchCase::IgnoreCase))
	{
		return TEXT("Inside the semicircle behind the head string.");
	}
	return FString();
}

const TArray<FPtHudHelpSection>& PtHud::HelpSections()
{
	static const TArray<FPtHudHelpSection> Sections = {
		Section(TEXT("Exit"), {{TEXT("Leave"), TEXT("escape")}}),
		Section(TEXT("Camera controls"),
			{{TEXT("Rotate"), TEXT("mouse")}, {TEXT("Pan"), TEXT("hold v + mouse")},
				{TEXT("Zoom"), TEXT("hold left-click + mouse")}}),
		Section(TEXT("Aim controls"),
			{{TEXT("Enter aim mode"), TEXT("a")}, {TEXT("Apply english"), TEXT("hold e + mouse")},
				{TEXT("Elevate cue"), TEXT("hold b + mouse")}, {TEXT("Adjust power"), TEXT("hold x + mouse")},
				{TEXT("Precise aiming"), TEXT("hold f + mouse")}, {TEXT("Raise head"), TEXT("hold t + mouse")}}),
		Section(TEXT("Shot controls"),
			{{TEXT("Stroke"), TEXT("hold s"), TEXT("move the mouse down, then up")},
				{TEXT("Take next shot"), TEXT("a"), TEXT("")},
				{TEXT("Undo shot"), TEXT("z"), TEXT("not available yet: the protocol has no undo")},
				{TEXT("Replay shot"), TEXT("r"), TEXT("")}, {TEXT("Pause shot"), TEXT("space"), TEXT("")},
				// Wave D: as C8 binds them (scrubbing works while the shot plays, too).
				{TEXT("Rewind"), TEXT("hold left-arrow"), TEXT("hold f as well for fine steps")},
				{TEXT("Fast forward"), TEXT("hold right-arrow"), TEXT("hold f as well for fine steps")},
				{TEXT("Slow down"), TEXT("down-arrow"), TEXT("")}, {TEXT("Speed up"), TEXT("up-arrow"), TEXT("")},
				{TEXT("Previous shot"), TEXT("p"), TEXT("watch it again; also while aiming")},
				{TEXT("Next shot"), TEXT("n"), TEXT("ends the playback")}}),
		Section(TEXT("Situational controls (not always active)"),
			{{TEXT("Call shot"), TEXT("hold c"),
				 TEXT("mouse, click to confirm the ball, mouse, click to confirm the pocket")},
				{TEXT("Move ball"), TEXT("hold g"),
					TEXT("mouse, click to confirm the ball, mouse, click to confirm the move")},
				{TEXT("Cue different ball"), TEXT("hold q"), TEXT("mouse, click to confirm")}}),
	};
	return Sections;
}

const TCHAR* PtHud::LogTag(EPtHudLogKind Kind)
{
	switch (Kind)
	{
	case EPtHudLogKind::Ok:
		return TEXT("[ok]");
	case EPtHudLogKind::Foul:
		return TEXT("[foul]");
	default:
		return TEXT("[info]");
	}
}

const TCHAR* PtHud::LogSymbol(EPtHudLogKind Kind)
{
	switch (Kind)
	{
	case EPtHudLogKind::Ok:
		return TEXT("+");
	case EPtHudLogKind::Foul:
		return TEXT("!");
	default:
		return TEXT("•");
	}
}

void PtHud::SplitKeyCaps(const FString& Text, TArray<FString>& OutParts, TArray<bool>& OutCaps)
{
	OutParts.Reset();
	OutCaps.Reset();
	TArray<FString> Pieces;
	Text.ParseIntoArray(Pieces, TEXT("`"), false);
	// Pieces alternate: text, cap, text, cap, ... An odd number of backticks leaves the last
	// cap unclosed; it is shown as plain text then.
	const bool bBalanced = (Pieces.Num() % 2) == 1;
	for (int32 i = 0; i < Pieces.Num(); ++i)
	{
		if (Pieces[i].IsEmpty())
		{
			continue;
		}
		const bool bCap = (i % 2) == 1 && (bBalanced || i + 1 < Pieces.Num());
		OutParts.Add(Pieces[i]);
		OutCaps.Add(bCap);
	}
}

void FPtHudModel::SetState(const FPtState& State)
{
	bHaveState = true;
	Players.Reset();
	for (int32 i = 0; i < State.Players.Num(); ++i)
	{
		FPtHudPlayerRow Row;
		Row.Name = State.Players[i].Name;
		const double* Score = State.Scores.Find(Row.Name);
		Row.Score = PtHud::FormatScore(Score != nullptr ? *Score : 0.0);
		Row.bActive = (i == State.ActivePlayer);
		Players.Add(MoveTemp(Row));
	}
	int32 OnTable = 0;
	for (const FPtBall& Ball : State.Balls)
	{
		OnTable += Ball.bOnTable ? 1 : 0;
	}
	StatsLine = FString::Printf(TEXT("Inning %d · Shot %d · %d %s on table"), State.Inning, State.ShotNumber,
		OnTable, OnTable == 1 ? TEXT("ball") : TEXT("balls"));
	BallInHandText = PtHud::BallInHandOption(State.BallInHand);
	++PlayersRevision;
}

void FPtHudModel::AddLogLines(const TArray<FString>& Lines, double NowSeconds)
{
	for (const FString& Line : Lines)
	{
		if (Line.IsEmpty())
		{
			continue;
		}
		FPtHudLogLine Entry;
		Entry.Kind = PtHud::ClassifyLogLine(Line);
		Entry.Text = Line;
		Entry.AddedSeconds = NowSeconds;
		Log.Add(MoveTemp(Entry));
	}
	if (Log.Num() > PtHud::MaxLogLines)
	{
		Log.RemoveAt(0, Log.Num() - PtHud::MaxLogLines);
	}
	++LogRevision;
}
