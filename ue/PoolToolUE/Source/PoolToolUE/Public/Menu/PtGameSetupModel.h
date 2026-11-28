// Owner: C7 (menus and settings). The logic of the game setup menu without any widget, so
// that it is tested without a window: which game types and tables the server offers
// (welcome), which table fits which game type, and the new_game request the choices make.
//
// The rule that matters: a game that needs pockets (eight ball, nine ball, snooker) is never
// offered on a table without pockets, and a carom game (three cushion, sum to three) is never
// offered on a table with pockets. Snooker is offered only on snooker tables. The decision
// is made from the table geometry of the welcome (pockets, table type); a server that sends
// no geometry gets a decision from the table's name.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtProtocol.h"
#include "Core/PtTypes.h"

class POOLTOOLUE_API FPtGameSetupModel
{
public:
	/** Take the offers of a welcome (game types, tables, geometries, defaults). */
	void SetWelcome(const FPtWelcome& Welcome);

	/** Forget the offers (no connection). */
	void Clear();

	/** Whether a welcome with at least one game type and table was set. */
	bool HasOffers() const;

	/** The game types of the welcome, in its order. */
	const TArray<FString>& GetGameTypes() const { return GameTypes; }

	/** Every table of the welcome. */
	const TArray<FString>& GetTables() const { return Tables; }

	/** Whether this game type needs pockets (pool games) or is played on a table without (carom). */
	bool GameNeedsPockets(const FString& GameType) const;

	/** Whether the table has pockets (from its geometry, else from its name). */
	bool TableHasPockets(const FString& TableName) const;

	/** Whether the table is a snooker table. */
	bool IsSnookerTable(const FString& TableName) const;

	/** Whether this game type may be played on this table. */
	bool IsTableAllowed(const FString& GameType, const FString& TableName) const;

	/** The tables this game type may be played on, its default table first. */
	TArray<FString> GetTablesFor(const FString& GameType) const;

	/** The game type's default table (from welcome.game_defaults, else the first allowed table); empty if none. */
	FString GetDefaultTable(const FString& GameType) const;

	/** Requested if the game type may be played on it, else the default table. Empty Requested: the default. */
	FString ResolveTable(const FString& GameType, const FString& Requested) const;

	/** The geometry of a table if the welcome sent it. */
	const FPtTableGeometry* FindGeometry(const FString& TableName) const;

	/**
	 * The request for these gameplay settings, checked against the offers. Fails (false, a
	 * message for the player in OutError) without offers, for a game type or table the server
	 * does not offer, for a table that does not fit the game type and for player names that
	 * repeat. The table is left unset when it is the game type's default.
	 */
	bool BuildRequest(const FPtGameplaySettings& Gameplay, FPtNewGame& OutRequest, FString& OutError) const;

	/**
	 * Names for the player fields: trimmed, at most 32 characters, an empty field becomes
	 * "Player <n>". False with OutError when two names are equal (ignoring case).
	 */
	static bool NormalizePlayers(const TArray<FString>& Raw, TArray<FString>& OutNames, FString& OutError);

	/** "NINEBALL" as "Nine Ball". */
	static FText DisplayGameType(const FString& GameType);

	/** "SEVEN_FOOT_SHOWOOD" as "7 Ft Showood", "BILLIARD_WIP" as "Billiard (work in progress)". */
	static FText DisplayTable(const FString& TableName);

private:
	TArray<FString> GameTypes;
	TArray<FString> Tables;
	TMap<FString, FPtTableGeometry> Geometries;
	TMap<FString, FPtGameDefaults> Defaults;
};
