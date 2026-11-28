// Owner: C6 (HUD). The data behind the HUD, free of any widget: what the subsystem was told
// (stroke, state, log, flags) and the texts and fractions derived from it. The widget only
// draws this; the tests check it without a window.
//
// Markup in texts: a part between backticks is drawn as a key cap ("Press `s` to shoot").

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTypes.h"

/** Colour class of a log line. The server sends plain strings, so the class is guessed. */
enum class EPtHudLogKind : uint8
{
	/** Good news: a point, a win, "is up". Blue, "+ [ok]". */
	Ok,
	/** Everything else. Violet, "- [info]". */
	Info,
	/** A foul or an error. Orange, "! [foul]". */
	Foul,
};

struct FPtHudLogLine
{
	EPtHudLogKind Kind = EPtHudLogKind::Info;
	FString Text;
	/** FPlatformTime::Seconds() when the line was added (the new line fades in). */
	double AddedSeconds = 0.0;
};

struct FPtHudPlayerRow
{
	FString Name;
	/** Score as text: whole numbers without decimals. */
	FString Score;
	bool bActive = false;
};

struct FPtHudHelpRow
{
	FString Action;
	/** Key cap text, e.g. "hold v + mouse". */
	FString Keys;
	/** Dim text on a line below, e.g. "the shot must be paused"; may be empty. */
	FString Note;
};

struct FPtHudHelpSection
{
	FString Title;
	TArray<FPtHudHelpRow> Rows;
};

namespace PtHud
{
	/** The log window shows at most this many lines (pooltool: ten). */
	inline constexpr int32 MaxLogLines = 10;
	/** Seconds a new log line takes to fade in. */
	inline constexpr double LogFadeSeconds = 0.6;
	/** The power bar runs from 0 to this speed in m/s (pooltool's HUD range). */
	inline constexpr double PowerBarMax = 7.0;

	POOLTOOLUE_API EPtHudLogKind ClassifyLogLine(const FString& Line);

	/** "(0.250, 0.400)": a = side, b = height. */
	POOLTOOLUE_API FString FormatEnglish(double A, double B);
	/** "18.00 deg". */
	POOLTOOLUE_API FString FormatJack(double ThetaDegrees);
	/** "2.50 m/s". */
	POOLTOOLUE_API FString FormatPower(double V0);
	/** 0 to 1 along the power bar. */
	POOLTOOLUE_API float PowerFraction(double V0);
	/** "3", "2.5". */
	POOLTOOLUE_API FString FormatScore(double Score);

	/** "Anywhere on the table." for a PtProtocol::BallInHand value; empty for NONE or unknown. */
	POOLTOOLUE_API FString BallInHandOption(const FString& BallInHand);

	/** The help overlay's content (pooltool's help text). The key labels live only here. */
	POOLTOOLUE_API const TArray<FPtHudHelpSection>& HelpSections();

	/** The word of a log line: "[ok]", "[info]", "[foul]". */
	POOLTOOLUE_API const TCHAR* LogTag(EPtHudLogKind Kind);
	/** The symbol in front of it: "+", a bullet, "!" (the class is never told by colour alone). */
	POOLTOOLUE_API const TCHAR* LogSymbol(EPtHudLogKind Kind);
	/** Splits "a `b` c" into parts; Caps[i] tells whether part i is a key cap. */
	POOLTOOLUE_API void SplitKeyCaps(const FString& Text, TArray<FString>& OutParts, TArray<bool>& OutCaps);
}

/** What the HUD shows. Shared between the subsystem (writes) and the widget (reads). */
struct POOLTOOLUE_API FPtHudModel
{
	bool bVisible = true;
	FPtHudElements Elements;
	FPtStroke Stroke;

	bool bHaveState = false;
	TArray<FPtHudPlayerRow> Players;
	/** "Inning 4 · Shot 11 · 8 balls on table". */
	FString StatsLine;
	/** The state's ball_in_hand option as a sentence; empty when none. */
	FString BallInHandText;

	TArray<FPtHudLogLine> Log;
	/** Counts changes of Players and Log, so the widget rebuilds only those. */
	int32 PlayersRevision = 0;
	int32 LogRevision = 0;

	bool bHelp = false;
	bool bBallInHandHint = false;
	FString Message;

	void SetState(const FPtState& State);
	void AddLogLines(const TArray<FString>& Lines, double NowSeconds);

	// What is on screen right now (the HUD is hidden as a whole, or element by element).
	bool ShowEnglish() const { return bVisible && Elements.bEnglish; }
	bool ShowJack() const { return bVisible && Elements.bJack; }
	bool ShowPower() const { return bVisible && Elements.bPower; }
	bool ShowPlayerStats() const { return bVisible && Elements.bPlayerStats && bHaveState && Players.Num() > 0; }
	bool ShowHelpOverlay() const { return bVisible && Elements.bHelp && bHelp; }
	/** The "Press h to toggle help" reminder. */
	bool ShowHelpHint() const { return bVisible && Elements.bHelp && !bHelp; }
	bool ShowLog() const { return bVisible && Elements.bLog && Log.Num() > 0; }
	bool ShowLogo() const { return bVisible && Elements.bLogo; }
	bool ShowBallInHand() const { return bVisible && bBallInHandHint; }
	bool ShowMessage() const { return bVisible && !Message.IsEmpty(); }
};
