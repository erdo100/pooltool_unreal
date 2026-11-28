// Owner: C7 (menus and settings). Stub by B1.

#include "Settings/PtUserSettings.h"

#include "Engine/Engine.h"

UPtUserSettings* UPtUserSettings::Get()
{
	return GEngine != nullptr ? Cast<UPtUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

FPtNewGame UPtUserSettings::MakeNewGame() const
{
	FPtNewGame Request;
	Request.GameType = Gameplay.GameType;
	if (!Gameplay.TableName.IsEmpty())
	{
		Request.Table = Gameplay.TableName;
	}
	if (Gameplay.Players.Num() > 0)
	{
		TArray<FPtPlayer> Players;
		for (const FString& Name : Gameplay.Players)
		{
			FPtPlayer Player;
			Player.Name = Name;
			Players.Add(Player);
		}
		Request.Players = Players;
	}
	Request.bEnforceRules = Gameplay.bEnforceRules;
	Request.bThreeDimensional = Gameplay.bThreeDimensional;
	Request.bCueCollision = Gameplay.bCueCollision;
	return Request;
}

void UPtUserSettings::ApplyPoolToolSettings()
{
	SaveSettings();
}
