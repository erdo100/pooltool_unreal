// Owner: the integrator (wave E, E3.4). Every asset path the C++ loads exists in the built
// Content/ and loads. The packages' own tests run without Content/ on purpose (WAVE_C.md 6)
// and compare a path with itself, and a missing asset is only a warning in the game: a
// renamed import or a changed path constant would ship plain spheres, a plain table and no
// sounds while every check stayed green. Without Content/ (a fresh worktree) this test is
// skipped with a "skipped: no Content/" warning, which run_tests.ps1 -RequireContent fails on.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/PtAudioSchedule.h"
#include "Cue/PtCueActor.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Table/PtBallActor.h"
#include "Table/PtBallSetData.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableMaterials.h"

namespace PtAssetPathsTest
{
	/** Ball sets and table models the server names (the recorded welcome and states). */
	bool ReadServerNames(TSet<FString>& OutBallSets, TSet<FString>& OutModels, FString& OutError)
	{
		const FString Path = FPaths::Combine(PtTest::FixtureDir(), TEXT("protocol/mock_game.json"));
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Text), Root) ||
			!Root.IsValid())
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		const TSharedPtr<FJsonObject>* Welcome = nullptr;
		const TSharedPtr<FJsonObject>* Defaults = nullptr;
		if (Root->TryGetObjectField(TEXT("welcome"), Welcome) && (*Welcome)->TryGetObjectField(TEXT("game_defaults"), Defaults))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*Defaults)->Values)
			{
				FString Set;
				const TSharedPtr<FJsonObject>* GameDefault = nullptr;
				if (Entry.Value->TryGetObject(GameDefault) && (*GameDefault)->TryGetStringField(TEXT("ball_set"), Set))
				{
					OutBallSets.Add(Set);
				}
			}
		}
		for (const TCHAR* Section : {TEXT("states"), TEXT("shots")})
		{
			const TSharedPtr<FJsonObject>* Items = nullptr;
			if (!Root->TryGetObjectField(Section, Items))
			{
				continue;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*Items)->Values)
			{
				const TSharedPtr<FJsonObject>* Item = nullptr; // "shots" names the golden shot of a game type
				const TSharedPtr<FJsonObject>* Table = nullptr;
				FString Model;
				if (Entry.Value->TryGetObject(Item) && (*Item)->TryGetObjectField(TEXT("table"), Table) && (*Table)->TryGetStringField(TEXT("model"), Model))
				{
					OutModels.Add(Model);
				}
			}
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtAssetPathsTest, "PoolToolUE.Assets.Paths", PtTestFlags)

bool FPtAssetPathsTest::RunTest(const FString& Parameters)
{
	using namespace PtAssetPathsTest;
	if (!FPackageName::DoesPackageExist(TEXT("/Game/PoolTool/Maps/Main")))
	{
		AddWarning(TEXT("skipped: no Content/ (run ue\\tools\\rebuild_assets.ps1); the asset paths were not checked"));
		return true;
	}
	int32 Checked = 0;
	auto Require = [this, &Checked](const FString& What, const FString& ObjectPath) -> UObject*
	{
		++Checked;
		const FString Package = FPackageName::ObjectPathToPackageName(ObjectPath);
		if (!FPackageName::DoesPackageExist(Package))
		{
			AddError(FString::Printf(TEXT("%s: no asset %s"), *What, *ObjectPath));
			return nullptr;
		}
		UObject* Loaded = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
		TestNotNull(FString::Printf(TEXT("%s: %s loads"), *What, *ObjectPath), Loaded);
		return Loaded;
	};

	// C3: the four parent materials of the procedural table and the stand-ins.
	for (const EPtSurfaceKind Kind : {EPtSurfaceKind::Cloth, EPtSurfaceKind::Wood, EPtSurfaceKind::Paint, EPtSurfaceKind::Emissive})
	{
		Require(TEXT("table material"), PtTableMaterials::ParentPath(Kind));
	}

	// C3: every ball set and table model the server names.
	TSet<FString> BallSets;
	TSet<FString> Models;
	FString Error;
	if (!TestTrue(TEXT("server names ") + Error, ReadServerNames(BallSets, Models, Error)))
	{
		return false;
	}
	TestTrue(TEXT("ball sets named"), BallSets.Num() >= 3);
	TestTrue(TEXT("table models named"), Models.Num() >= 2);
	for (const FString& Set : BallSets)
	{
		const UPtBallSetData* Data = Cast<UPtBallSetData>(Require(TEXT("ball set ") + Set, UPtBallSetData::AssetPath(Set)));
		if (Data == nullptr)
		{
			continue;
		}
		TestTrue(TEXT("ball set ") + Set + TEXT(" has models"), Data->Models.Num() > 0);
		for (const TPair<FString, TSoftObjectPtr<UStaticMesh>>& Model : Data->Models)
		{
			++Checked;
			TestNotNull(FString::Printf(TEXT("ball %s of %s loads (%s)"), *Model.Key, *Set, *Model.Value.ToString()), Model.Value.LoadSynchronous());
			TestNotNull(FString::Printf(TEXT("ball %s of %s through APtBallActor::FindModel"), *Model.Key, *Set), APtBallActor::FindModel(Set, Model.Key));
		}
	}
	for (const FString& Model : Models)
	{
		Require(TEXT("table model ") + Model, APtTableActor::ModelPath(Model));
	}

	// C4: the cue; D4: the contact shadow; D3: every sound.
	for (const FString& Path : APtCueActor::GetModelPaths())
	{
		Require(TEXT("cue mesh"), Path);
	}
	Require(TEXT("contact shadow"), APtBallActor::GetContactShadowMaterialPath());
	for (const EPtSoundKind Kind : {EPtSoundKind::CueStrike, EPtSoundKind::BallBall, EPtSoundKind::Cushion, EPtSoundKind::PocketDrop,
			 EPtSoundKind::PocketBottom, EPtSoundKind::ClothLand, EPtSoundKind::RollLoop})
	{
		const FString Path = PtAudio::GetAssetPath(Kind);
		Require(TEXT("sound"), Path + TEXT(".") + FPackageName::GetShortName(Path));
	}
	AddInfo(FString::Printf(TEXT("%d asset paths checked"), Checked));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
