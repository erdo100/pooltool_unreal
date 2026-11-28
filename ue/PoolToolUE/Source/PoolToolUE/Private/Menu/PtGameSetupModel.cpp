// Owner: C7 (menus and settings). See PtGameSetupModel.h.

#include "Menu/PtGameSetupModel.h"

namespace
{
	constexpr int32 MaxPlayerNameLength = 32;

	/** Games of pooltool that are played on a table without pockets, used when the server sends no defaults. */
	bool IsKnownCaromGame(const FString& GameType)
	{
		return GameType == TEXT("THREECUSHION") || GameType == TEXT("SUMTOTHREE");
	}

	bool NameLooksLikeCarom(const FString& TableName)
	{
		return TableName.Contains(TEXT("BILLIARD")) || TableName.Contains(TEXT("SUMTOTHREE")) || TableName.Contains(TEXT("CAROM"));
	}

	FString TitleWord(const FString& Word)
	{
		if (Word.IsEmpty())
		{
			return Word;
		}
		return Word.Left(1).ToUpper() + Word.Mid(1).ToLower();
	}

	FString TitleCase(const FString& Name)
	{
		TArray<FString> Words;
		Name.ParseIntoArray(Words, TEXT("_"), true);
		FString Out;
		for (const FString& Word : Words)
		{
			Out += (Out.IsEmpty() ? TEXT("") : TEXT(" ")) + TitleWord(Word);
		}
		return Out;
	}
}

void FPtGameSetupModel::SetWelcome(const FPtWelcome& Welcome)
{
	Clear();
	GameTypes = Welcome.GameTypes;
	Tables = Welcome.Tables;
	if (Welcome.TableGeometries.IsSet())
	{
		Geometries = *Welcome.TableGeometries;
	}
	if (Welcome.GameDefaults.IsSet())
	{
		Defaults = *Welcome.GameDefaults;
	}
}

void FPtGameSetupModel::Clear()
{
	GameTypes.Reset();
	Tables.Reset();
	Geometries.Reset();
	Defaults.Reset();
}

bool FPtGameSetupModel::HasOffers() const
{
	return GameTypes.Num() > 0 && Tables.Num() > 0;
}

const FPtTableGeometry* FPtGameSetupModel::FindGeometry(const FString& TableName) const
{
	return Geometries.Find(TableName);
}

bool FPtGameSetupModel::TableHasPockets(const FString& TableName) const
{
	if (const FPtTableGeometry* Geometry = FindGeometry(TableName))
	{
		return Geometry->Pockets.Num() > 0;
	}
	return !NameLooksLikeCarom(TableName);
}

bool FPtGameSetupModel::IsSnookerTable(const FString& TableName) const
{
	if (const FPtTableGeometry* Geometry = FindGeometry(TableName))
	{
		return Geometry->TableType == TEXT("SNOOKER");
	}
	return TableName.Contains(TEXT("SNOOKER"));
}

bool FPtGameSetupModel::GameNeedsPockets(const FString& GameType) const
{
	if (const FPtGameDefaults* Default = Defaults.Find(GameType))
	{
		if (Geometries.Contains(Default->TableName))
		{
			return TableHasPockets(Default->TableName);
		}
	}
	return !IsKnownCaromGame(GameType);
}

bool FPtGameSetupModel::IsTableAllowed(const FString& GameType, const FString& TableName) const
{
	if (!GameTypes.Contains(GameType) || !Tables.Contains(TableName))
	{
		return false;
	}
	if (GameNeedsPockets(GameType) != TableHasPockets(TableName))
	{
		return false;
	}
	if (GameType == TEXT("SNOOKER") && !IsSnookerTable(TableName))
	{
		return false;
	}
	return true;
}

FString FPtGameSetupModel::GetDefaultTable(const FString& GameType) const
{
	if (const FPtGameDefaults* Default = Defaults.Find(GameType))
	{
		if (IsTableAllowed(GameType, Default->TableName))
		{
			return Default->TableName;
		}
	}
	for (const FString& Table : Tables)
	{
		if (IsTableAllowed(GameType, Table))
		{
			return Table;
		}
	}
	return FString();
}

TArray<FString> FPtGameSetupModel::GetTablesFor(const FString& GameType) const
{
	TArray<FString> Result;
	const FString Default = GetDefaultTable(GameType);
	if (!Default.IsEmpty())
	{
		Result.Add(Default);
	}
	for (const FString& Table : Tables)
	{
		if (Table != Default && IsTableAllowed(GameType, Table))
		{
			Result.Add(Table);
		}
	}
	return Result;
}

FString FPtGameSetupModel::ResolveTable(const FString& GameType, const FString& Requested) const
{
	if (!Requested.IsEmpty() && IsTableAllowed(GameType, Requested))
	{
		return Requested;
	}
	return GetDefaultTable(GameType);
}

bool FPtGameSetupModel::NormalizePlayers(const TArray<FString>& Raw, TArray<FString>& OutNames, FString& OutError)
{
	OutNames.Reset();
	OutError.Reset();
	for (int32 Index = 0; Index < Raw.Num(); ++Index)
	{
		FString Name = Raw[Index].TrimStartAndEnd().Left(MaxPlayerNameLength).TrimEnd();
		if (Name.IsEmpty())
		{
			Name = FString::Printf(TEXT("Player %d"), Index + 1);
		}
		for (const FString& Other : OutNames)
		{
			if (Other.Equals(Name, ESearchCase::IgnoreCase))
			{
				OutError = TEXT("The players need different names.");
				return false;
			}
		}
		OutNames.Add(Name);
	}
	return true;
}

bool FPtGameSetupModel::BuildRequest(const FPtGameplaySettings& Gameplay, FPtNewGame& OutRequest, FString& OutError) const
{
	OutRequest = FPtNewGame();
	OutError.Reset();
	if (!HasOffers())
	{
		OutError = TEXT("Waiting for the game server.");
		return false;
	}
	if (!GameTypes.Contains(Gameplay.GameType))
	{
		OutError = FString::Printf(TEXT("The server does not offer the game type %s."), *Gameplay.GameType);
		return false;
	}
	const FString Table = ResolveTable(Gameplay.GameType, Gameplay.TableName);
	if (Table.IsEmpty())
	{
		OutError = FString::Printf(TEXT("No table fits %s."), *DisplayGameType(Gameplay.GameType).ToString());
		return false;
	}
	if (!Gameplay.TableName.IsEmpty() && Table != Gameplay.TableName)
	{
		OutError = FString::Printf(TEXT("%s does not fit %s."), *DisplayTable(Gameplay.TableName).ToString(), *DisplayGameType(Gameplay.GameType).ToString());
		return false;
	}

	OutRequest.GameType = Gameplay.GameType;
	if (Table != GetDefaultTable(Gameplay.GameType))
	{
		OutRequest.Table = Table;
	}
	if (Gameplay.Players.Num() > 0)
	{
		TArray<FString> Names;
		if (!NormalizePlayers(Gameplay.Players, Names, OutError))
		{
			return false;
		}
		TArray<FPtPlayer> Players;
		for (const FString& Name : Names)
		{
			FPtPlayer Player;
			Player.Name = Name;
			Players.Add(Player);
		}
		OutRequest.Players = Players;
	}
	OutRequest.bEnforceRules = Gameplay.bEnforceRules;
	OutRequest.bThreeDimensional = Gameplay.bThreeDimensional;
	OutRequest.bCueCollision = Gameplay.bCueCollision;
	return true;
}

FText FPtGameSetupModel::DisplayGameType(const FString& GameType)
{
	static const TMap<FString, FString> Known = {
		{TEXT("EIGHTBALL"), TEXT("Eight Ball")},
		{TEXT("NINEBALL"), TEXT("Nine Ball")},
		{TEXT("THREECUSHION"), TEXT("Three Cushion")},
		{TEXT("SNOOKER"), TEXT("Snooker")},
		{TEXT("SUMTOTHREE"), TEXT("Sum to Three")},
	};
	if (const FString* Name = Known.Find(GameType))
	{
		return FText::FromString(*Name);
	}
	return FText::FromString(TitleCase(GameType));
}

FText FPtGameSetupModel::DisplayTable(const FString& TableName)
{
	TArray<FString> Words;
	TableName.ParseIntoArray(Words, TEXT("_"), true);
	FString Out;
	FString Suffix;
	for (const FString& Word : Words)
	{
		FString Shown;
		if (Word == TEXT("WIP"))
		{
			Suffix = TEXT(" (work in progress)");
			continue;
		}
		else if (Word == TEXT("SEVEN"))
		{
			Shown = TEXT("7");
		}
		else if (Word == TEXT("FOOT"))
		{
			Shown = TEXT("Ft");
		}
		else if (Word == TEXT("SUMTOTHREE"))
		{
			Shown = TEXT("Sum to Three");
		}
		else
		{
			Shown = TitleWord(Word);
		}
		Out += (Out.IsEmpty() ? TEXT("") : TEXT(" ")) + Shown;
	}
	return FText::FromString(Out + Suffix);
}
