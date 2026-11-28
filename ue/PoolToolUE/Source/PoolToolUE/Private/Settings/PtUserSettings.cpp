// Owner: C7 (menus and settings). See PtUserSettings.h for the mapping onto Unreal.

#include "Settings/PtUserSettings.h"

#include "Core/PtLog.h"
#include "Menu/PtGameSetupModel.h"
#include "Table/PtTableSubsystem.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"

namespace
{
	constexpr int32 MaxQualityLevel = 4;
	constexpr int32 MinFrameRate = 5;
	constexpr int32 MaxFrameRate = 1000;
	constexpr int32 MaxPlayerNameLength = 32;

	void SetMaxFpsCVar(int32 Fps)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
		{
			Variable->Set(Fps, ECVF_SetByGameSetting);
		}
	}
}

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
	TArray<FString> Names;
	FString NamesError;
	if (Gameplay.Players.Num() > 0 && FPtGameSetupModel::NormalizePlayers(Gameplay.Players, Names, NamesError))
	{
		TArray<FPtPlayer> Players;
		for (const FString& Name : Names)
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

int32 UPtUserSettings::ClampFrameRate(int32 Fps)
{
	if (Fps <= 0)
	{
		return 0;
	}
	return FMath::Clamp(Fps, MinFrameRate, MaxFrameRate);
}

void UPtUserSettings::Sanitize()
{
	Graphics.Quality = FMath::Clamp(Graphics.Quality, 0, MaxQualityLevel);
	Graphics.MaxFps = ClampFrameRate(Graphics.MaxFps);
	Graphics.InactiveFps = ClampFrameRate(Graphics.InactiveFps);
	Graphics.CaromTableStyle = Graphics.CaromTableStyle.TrimStartAndEnd();
	CaromCloth = CaromCloth.TrimStartAndEnd();
	Gameplay.GameType = Gameplay.GameType.TrimStartAndEnd();
	Gameplay.TableName = Gameplay.TableName.TrimStartAndEnd();
	for (FString& Name : Gameplay.Players)
	{
		Name = Name.TrimStartAndEnd().Left(MaxPlayerNameLength);
	}
	// Only empty names: "pooltool's default players". One empty name stays: it means Player <n>.
	if (!Gameplay.Players.ContainsByPredicate([](const FString& Name) { return !Name.IsEmpty(); }))
	{
		Gameplay.Players.Reset();
	}
}

void UPtUserSettings::ResetPoolToolDefaults()
{
	Graphics = FPtGraphicsSettings();
	Hud = FPtHudElements();
	bFloor = true;
	bTable = true;
	bAdvancedShader = true;
	bLighting = true;
	bPhysicallyBased = true;
	CaromCloth.Reset();
}

int32 UPtUserSettings::GetShadowQualityLevel() const
{
	if (!Graphics.bShadows)
	{
		return 0;
	}
	return FMath::Clamp(Graphics.Quality, 0, 3);
}

int32 UPtUserSettings::GetShadingQualityLevel() const
{
	if (!bAdvancedShader)
	{
		return 0;
	}
	const int32 Level = FMath::Clamp(Graphics.Quality, 0, 3);
	return bPhysicallyBased ? FMath::Max(Level, 2) : Level;
}

int32 UPtUserSettings::GetEffectiveFps(bool bActive) const
{
	return ClampFrameRate(bActive ? Graphics.MaxFps : Graphics.InactiveFps);
}

bool UPtUserSettings::IsAnyHudElementShown() const
{
	return Hud.bEnglish || Hud.bJack || Hud.bPower || Hud.bPlayerStats || Hud.bHelp || Hud.bLog || Hud.bLogo;
}

void UPtUserSettings::SetAllHudElements(bool bShown)
{
	Hud.bEnglish = bShown;
	Hud.bJack = bShown;
	Hud.bPower = bShown;
	Hud.bPlayerStats = bShown;
	Hud.bHelp = bShown;
	Hud.bLog = bShown;
	Hud.bLogo = bShown;
}

FName UPtUserSettings::GetCaromStyleName() const
{
	return Graphics.CaromTableStyle.IsEmpty() ? FName() : FName(*Graphics.CaromTableStyle);
}

FName UPtUserSettings::GetCaromClothName() const
{
	return CaromCloth.IsEmpty() ? FName() : FName(*CaromCloth);
}

void UPtUserSettings::ApplyCaromLook(UPtTableSubsystem& Tables) const
{
	// Only what changes: each setter rebuilds a carom table that is shown.
	const TArray<FName> Styles = Tables.GetCaromStyles();
	const FName Style = GetCaromStyleName();
	if (Styles.Num() > 0)
	{
		const FName Wanted = !Style.IsNone() && Styles.Contains(Style) ? Style : Styles[0];
		if (Tables.GetCaromStyle() != Wanted)
		{
			Tables.SetCaromStyle(Wanted);
		}
	}
	const FName Cloth = GetCaromClothName();
	const FName WantedCloth = !Cloth.IsNone() && Tables.GetCaromCloths().Contains(Cloth) ? Cloth : FName();
	if (Tables.GetCaromCloth() != WantedCloth)
	{
		Tables.SetCaromCloth(WantedCloth);
	}
}

void UPtUserSettings::ApplyGraphicsToEngine()
{
	Sanitize();
	ScalabilityQuality.SetFromSingleQualityLevel(Graphics.Quality);
	ScalabilityQuality.SetShadowQuality(GetShadowQualityLevel());
	ScalabilityQuality.SetShadingQuality(GetShadingQualityLevel());
	SetFrameRateLimit(static_cast<float>(Graphics.MaxFps));
	ApplyNonResolutionSettings();
}

void UPtUserSettings::ApplyNonResolutionSettings()
{
	// The PoolTool fields are the truth; the engine's cached scalability follows them.
	ScalabilityQuality.SetFromSingleQualityLevel(FMath::Clamp(Graphics.Quality, 0, MaxQualityLevel));
	ScalabilityQuality.SetShadowQuality(GetShadowQualityLevel());
	ScalabilityQuality.SetShadingQuality(GetShadingQualityLevel());
	Super::ApplyNonResolutionSettings();
	BindActivation();
	SetMaxFpsCVar(GetEffectiveFps(bWindowActive));
}

void UPtUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	ResetPoolToolDefaults();
}

void UPtUserSettings::BeginDestroy()
{
	if (bActivationBound && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().Remove(ActivationHandle);
	}
	bActivationBound = false;
	Super::BeginDestroy();
}

void UPtUserSettings::BindActivation()
{
	if (bActivationBound || !FSlateApplication::IsInitialized() || HasAnyFlags(RF_ClassDefaultObject))
	{
		return;
	}
	ActivationHandle = FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this, &UPtUserSettings::OnActivationChanged);
	bActivationBound = true;
}

void UPtUserSettings::OnActivationChanged(bool bActive)
{
	bWindowActive = bActive;
	SetMaxFpsCVar(GetEffectiveFps(bActive));
}

void UPtUserSettings::ApplyPoolToolSettings()
{
	ApplyGraphicsToEngine();
	SaveSettings();
}
