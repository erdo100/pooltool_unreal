// Owner: D4 (pocket drops and balls in the air). PoolToolUE.Pocket.*: where the contact
// shadow lies, the baskets under bare pockets, that the pool model has cups and the snooker
// model has none, and that the golden shots' drops and flights stay inside the pocket and
// above the cloth, the rails and the floor. Headless, no Content/ needed.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Core/PtLaunch.h"
#include "Core/PtUnits.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Mock/PtMockLink.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Table/PtBallActor.h"
#include "Table/PtPocketBasket.h"
#include "Table/PtPocketShadow.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableDemo.h"
#include "Table/PtTableSubsystem.h"
#include "Table/Tests/PtGltfReader.h"
#include "ProceduralMeshComponent.h"

namespace
{
	constexpr double Cm = PoolToolCore::CentimetresPerMetre;

	bool MockTable(FAutomationTestBase& Test, const FString& Name, FPtTableGeometry& Out)
	{
		PtTableDemo::FMockGame Mock;
		FString Error;
		if (!Test.TestTrue(TEXT("mock_game.json read: ") + Error, PtTableDemo::LoadMockGame(Mock, Error)))
		{
			return false;
		}
		const FPtTableGeometry* Found = Mock.Welcome.TableGeometries.IsSet() ? Mock.Welcome.TableGeometries->Find(Name) : nullptr;
		if (!Test.TestNotNull(*FString::Printf(TEXT("mock table %s"), *Name), Found))
		{
			return false;
		}
		Out = *Found;
		return true;
	}

	/** The glTF of a model, as the table tests find it. */
	FString ModelFile(const FString& Model)
	{
		const FString Folder = FPaths::Combine(PtLaunch::GetRepositoryRoot(), TEXT("pooltool/models/table"), Model);
		const FString Pbr = FPaths::Combine(Folder, Model + TEXT("_pbr.glb"));
		return FPaths::FileExists(Pbr) ? Pbr : FPaths::Combine(Folder, Model + TEXT(".glb"));
	}

	bool FixtureTable(const FString& Fixture, FString& OutTable)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		const TSharedPtr<FJsonObject>* Block = nullptr;
		return FFileHelper::LoadFileToString(Text, *(PtLaunch::GetFixtureDir() + Fixture + TEXT(".json"))) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root)
			&& Root.IsValid() && Root->TryGetObjectField(TEXT("fixture"), Block) && (*Block)->TryGetStringField(TEXT("table"), OutTable);
	}
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPocketShadowRulesTest, "PoolToolUE.Pocket.ShadowRules", PtTestFlags)

bool FPtPocketShadowRulesTest::RunTest(const FString& Parameters)
{
	FPtTableGeometry Pool;
	FPtTableGeometry Carom;
	if (!MockTable(*this, TEXT("SEVEN_FOOT_SHOWOOD"), Pool) || !MockTable(*this, TEXT("BILLIARD_WIP"), Carom))
	{
		return false;
	}
	const PtPocket::FShadowScene Scene = PtPocket::MakeShadowScene(Pool);
	TestTrue(TEXT("scene valid"), Scene.bValid);
	TestEqual(TEXT("six pockets"), Scene.Pockets.Num(), 6);
	TestNearlyEqual(TEXT("surface length (Unreal X)"), Scene.Surface.Max.X, Pool.L * Cm, 1e-9);
	TestNearlyEqual(TEXT("surface width (Unreal Y)"), Scene.Surface.Max.Y, Pool.W * Cm, 1e-9);
	TestNearlyEqual(TEXT("floor"), Scene.FloorZ, -70.8, 1e-9);
	TestFalse(TEXT("no scene without a table"), PtPocket::MakeShadowScene(FPtTableGeometry()).bValid);

	const double R = 2.8575;
	const FVector Middle(99.0, 49.5, 0.0);
	// On the cloth: full strength, a disc about the ball's size, a hair above the cloth.
	PtPocket::FContactShadow Rolling = PtPocket::ComputeContactShadow(Scene, Middle + FVector(0.0, 0.0, R), R);
	TestTrue(TEXT("rolling ball: shadow"), Rolling.bVisible && !Rolling.bOnFloor);
	TestNearlyEqual(TEXT("rolling: on the cloth"), Rolling.Location.Z, PtPocket::ShadowLift, 1e-9);
	TestNearlyEqual(TEXT("rolling: radius"), Rolling.Radius, R, 1e-9);
	TestNearlyEqual(TEXT("rolling: height"), Rolling.Height, 0.0, 1e-9);
	TestTrue(TEXT("rolling: under the ball"), FVector2D(Rolling.Location).Equals(FVector2D(Middle.X, Middle.Y), 1e-9));

	// In the air: the shadow stays on the cloth under the ball, grows and fades with height.
	double LastStrength = Rolling.Strength;
	double LastRadius = Rolling.Radius;
	for (const double Lift : {2.0, 10.0, 30.0, 60.0})
	{
		const PtPocket::FContactShadow Air = PtPocket::ComputeContactShadow(Scene, Middle + FVector(0.0, 0.0, R + Lift), R);
		TestTrue(*FString::Printf(TEXT("%.0f cm up: shadow"), Lift), Air.bVisible);
		TestNearlyEqual(*FString::Printf(TEXT("%.0f cm up: height"), Lift), Air.Height, Lift, 1e-9);
		TestTrue(*FString::Printf(TEXT("%.0f cm up: weaker"), Lift), Air.Strength < LastStrength);
		TestTrue(*FString::Printf(TEXT("%.0f cm up: wider"), Lift), Air.Radius > LastRadius);
		TestTrue(*FString::Printf(TEXT("%.0f cm up: still there"), Lift), Air.Strength > 0.1f);
		TestTrue(*FString::Printf(TEXT("%.0f cm up: on the cloth"), Lift), FMath::IsNearlyEqual(Air.Location.Z, PtPocket::ShadowLift, 1e-9));
		LastStrength = Air.Strength;
		LastRadius = Air.Radius;
	}

	// Over and in a pocket: none (the ball is leaving the cloth).
	for (const FPtPocket& Pocket : Pool.Pockets)
	{
		const FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
		TestFalse(*FString::Printf(TEXT("pocket %s: over the mouth"), *Pocket.Id), PtPocket::ComputeContactShadow(Scene, FVector(Centre.X, Centre.Y, R + 1.0), R).bVisible);
		TestFalse(*FString::Printf(TEXT("pocket %s: in the hole"), *Pocket.Id), PtPocket::ComputeContactShadow(Scene, FVector(Centre.X, Centre.Y, -5.0), R).bVisible);
	}
	// Below the cloth on the cloth: none; over the rail, in the apron: none.
	TestFalse(TEXT("below the cloth"), PtPocket::ComputeContactShadow(Scene, Middle + FVector(0.0, 0.0, -5.0), R).bVisible);
	const FVector OverRail(99.0, -6.0, 20.0);
	TestFalse(TEXT("over the rail"), PtPocket::ComputeContactShadow(Scene, OverRail, R).bVisible);

	// Beyond the table: the floor takes the shadow.
	const FVector Outside(99.0, -140.0, 0.0);
	const PtPocket::FContactShadow Landed = PtPocket::ComputeContactShadow(Scene, FVector(Outside.X, Outside.Y, Scene.FloorZ + R), R);
	TestTrue(TEXT("landed: shadow on the floor"), Landed.bVisible && Landed.bOnFloor);
	TestNearlyEqual(TEXT("landed: at the floor"), Landed.Location.Z, Scene.FloorZ + PtPocket::ShadowLift, 1e-9);
	TestNearlyEqual(TEXT("landed: height"), Landed.Height, 0.0, 1e-9);
	const PtPocket::FContactShadow Falling = PtPocket::ComputeContactShadow(Scene, FVector(Outside.X, Outside.Y, Scene.FloorZ + R + 25.0), R);
	TestTrue(TEXT("falling: shadow on the floor"), Falling.bVisible && Falling.bOnFloor && FMath::IsNearlyEqual(Falling.Height, 25.0, 1e-9));
	TestTrue(TEXT("falling: weaker than landed"), Falling.Strength < Landed.Strength);
	TestFalse(TEXT("below the floor"), PtPocket::ComputeContactShadow(Scene, FVector(Outside.X, Outside.Y, Scene.FloorZ - 20.0), R).bVisible);
	TestFalse(TEXT("no radius"), PtPocket::ComputeContactShadow(Scene, Middle, 0.0).bVisible);

	// A carom table has no pockets: every spot of the cloth takes a shadow.
	const PtPocket::FShadowScene CaromScene = PtPocket::MakeShadowScene(Carom);
	TestEqual(TEXT("carom: no pockets"), CaromScene.Pockets.Num(), 0);
	TestTrue(TEXT("carom: corner of the cloth"), PtPocket::ComputeContactShadow(CaromScene, FVector(1.0, 1.0, 3.075), 3.075).bVisible);
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPocketBasketsTest, "PoolToolUE.Pocket.Baskets", PtTestFlags)

bool FPtPocketBasketsTest::RunTest(const FString& Parameters)
{
	FPtTableGeometry Snooker;
	FPtTableGeometry Pool;
	FPtTableGeometry Carom;
	if (!MockTable(*this, TEXT("SNOOKER_GENERIC"), Snooker) || !MockTable(*this, TEXT("SEVEN_FOOT_SHOWOOD"), Pool) || !MockTable(*this, TEXT("BILLIARD_WIP"), Carom))
	{
		return false;
	}
	for (const FPtPocket& Pocket : Pool.Pockets)
	{
		TestTrue(*(TEXT("pool model has a cup under ") + Pocket.Id), PtPocket::PocketHasCup(TEXT("seven_foot_showood"), Pocket.Id));
	}
	for (const FPtPocket& Pocket : Snooker.Pockets)
	{
		TestEqual(*(TEXT("snooker model has a cup under ") + Pocket.Id), PtPocket::PocketHasCup(TEXT("snooker_generic"), Pocket.Id), Pocket.Id != TEXT("lc") && Pocket.Id != TEXT("rc"));
	}
	TestFalse(TEXT("an unknown model has none"), PtPocket::PocketHasCup(TEXT("no_such_model"), TEXT("lb")));
	TestTrue(TEXT("pool: no baskets"), PtPocket::MakeBaskets(Pool).IsEmpty());
	TestTrue(TEXT("carom: no baskets"), PtPocket::MakeBaskets(Carom).IsEmpty());

	const FPtMeshSection Baskets = PtPocket::MakeBaskets(Snooker);
	TestFalse(TEXT("snooker: baskets"), Baskets.IsEmpty());
	const double Bottom = PtPocket::BasketBottomZ(0.08);
	// A ball rests with its centre 8 cm down (the pocket's depth): the floor is under its lowest point.
	TestTrue(TEXT("floor under the resting ball (pool and snooker balls)"), Bottom < -8.0 - 2.8575);
	TestTrue(TEXT("floor not far below it"), Bottom > -8.0 - 4.0);

	int32 Outside = 0;
	int32 Above = 0;
	int32 Below = 0;
	int32 WallVertices = 0;
	for (int32 Index = 0; Index < Baskets.Vertices.Num(); ++Index)
	{
		const FVector& V = Baskets.Vertices[Index];
		bool bInside = false;
		for (const FPtPocket& Pocket : Snooker.Pockets)
		{
			const FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
			bInside = bInside || FVector2D::Distance(FVector2D(V.X, V.Y), FVector2D(Centre.X, Centre.Y)) <= Pocket.Radius * Cm + 1e-6;
		}
		Outside += bInside ? 0 : 1;
		Above += V.Z > 0.0 ? 1 : 0;
		Below += V.Z < Bottom - 1e-9 ? 1 : 0;
		// Wall normals point to the pocket's axis, the floor's up.
		if (FMath::Abs(Baskets.Normals[Index].Z) < 0.5)
		{
			++WallVertices;
			for (const FPtPocket& Pocket : Snooker.Pockets)
			{
				const FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
				const FVector2D ToAxis = FVector2D(Centre.X - V.X, Centre.Y - V.Y);
				if (ToAxis.Size() < Pocket.Radius * Cm + 1e-6)
				{
					TestTrue(TEXT("wall normal points to the axis"), FVector2D::DotProduct(FVector2D(Baskets.Normals[Index]), ToAxis.GetSafeNormal()) > 0.99);
				}
			}
		}
	}
	TestEqual(TEXT("every vertex within a pocket's circle"), Outside, 0);
	TestEqual(TEXT("nothing above the cloth"), Above, 0);
	TestEqual(TEXT("nothing under the floor"), Below, 0);
	// The two middle pockets have the baskets, 33 * 3 + 1 vertices each.
	TestEqual(TEXT("two baskets"), Baskets.Vertices.Num(), 2 * (33 * 3 + 1));
	TestTrue(TEXT("walls exist"), WallVertices >= 2 * 33 * 2);
	TestEqual(TEXT("whole triangles"), Baskets.Triangles.Num() % 3, 0);
	// Every triangle faces its normals (Unreal's winding, as C3's builder tests check).
	int32 Backwards = 0;
	for (int32 Index = 0; Index + 2 < Baskets.Triangles.Num(); Index += 3)
	{
		const int32 A = Baskets.Triangles[Index];
		const int32 B = Baskets.Triangles[Index + 1];
		const int32 C = Baskets.Triangles[Index + 2];
		const FVector Cross = FVector::CrossProduct(Baskets.Vertices[B] - Baskets.Vertices[A], Baskets.Vertices[C] - Baskets.Vertices[A]);
		Backwards += FVector::DotProduct(Cross, Baskets.Normals[A] + Baskets.Normals[B] + Baskets.Normals[C]) > 0.0 ? 1 : 0;
	}
	TestEqual(TEXT("triangles facing their normals"), Backwards, 0);

	// The actor shows them for the snooker model (or its stand-in: none), and none for the pool model.
	FPtTestWorld TestWorld;
	UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
	APtTableActor* Table = Tables->SpawnTable(TEXT("SNOOKER_GENERIC"), Snooker);
	if (TestNotNull(TEXT("snooker table"), Table))
	{
		TestNotNull(TEXT("pocket mesh component"), Table->GetPocketMesh());
		if (!Table->IsStandIn())
		{
			TestEqual(TEXT("snooker model: a basket section"), Table->GetPocketMesh()->GetNumSections(), 1);
		}
		else
		{
			TestEqual(TEXT("stand-in: no basket section"), Table->GetPocketMesh()->GetNumSections(), 0);
		}
	}
	Table = Tables->SpawnTable(TEXT("SEVEN_FOOT_SHOWOOD"), Pool);
	if (TestNotNull(TEXT("pool table"), Table))
	{
		TestEqual(TEXT("pool model: no basket"), Table->GetPocketMesh()->GetNumSections(), 0);
	}
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPocketCupsTest, "PoolToolUE.Pocket.PocketCups", PtTestFlags)

bool FPtPocketCupsTest::RunTest(const FString& Parameters)
{
	// Is there a floor under each pocket in the model itself? Count the model's vertices in
	// the middle of the pocket (inside 60 percent of its radius), from 5 cm down to the
	// pocket's depth: the pool model's cups (nodes pocket_*_holder) and the snooker model's
	// corner pockets put vertices there, its two middle pockets (a bare hole) none.
	// PtPocket::PocketHasCup says the same, per pocket; if pooltool's models change, this
	// test is where it shows.
	for (const TCHAR* Name : {TEXT("SEVEN_FOOT_SHOWOOD"), TEXT("SNOOKER_GENERIC")})
	{
		FPtTableGeometry Geometry;
		if (!MockTable(*this, Name, Geometry) || !TestTrue(TEXT("has a model"), Geometry.Model.IsSet()))
		{
			continue;
		}
		const FString Model = *Geometry.Model;
		TArray<FPtGltfNodeMesh> Meshes;
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("read %s: %s"), *ModelFile(Model), *Error), PtGltf::ReadMeshes(ModelFile(Model), Meshes, Error)))
		{
			continue;
		}
		for (const FPtPocket& Pocket : Geometry.Pockets)
		{
			const FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
			int32 Here = 0;
			double LowestHere = 0.0;
			for (const FPtGltfNodeMesh& Mesh : Meshes)
			{
				if (Mesh.Name.Contains(TEXT("shadow")))
				{
					continue;
				}
				for (const FVector& Point : Mesh.Positions)
				{
					const FVector P = PtGltf::ToPooltool(Point);
					const FVector World = PtUnits::ToUnrealLocation(PoolToolCore::PtVector{P.X, P.Y, P.Z});
					if (World.Z < -5.0 && World.Z > -Pocket.Depth * Cm - 3.0 && FVector2D::Distance(FVector2D(World.X, World.Y), FVector2D(Centre.X, Centre.Y)) < 0.6 * Pocket.Radius * Cm)
					{
						++Here;
						LowestHere = FMath::Min(LowestHere, World.Z);
					}
				}
			}
			AddInfo(FString::Printf(TEXT("%s pocket %s: %d vertices in the middle, lowest %.2f cm"), Name, *Pocket.Id, Here, LowestHere));
			TestEqual(*FString::Printf(TEXT("%s pocket %s: PtPocket::PocketHasCup agrees with the mesh"), *Model, *Pocket.Id), PtPocket::PocketHasCup(Model, Pocket.Id), Here > 0);
			if (Here > 0)
			{
				TestTrue(*FString::Printf(TEXT("%s pocket %s: the floor reaches below the resting ball's centre"), *Model, *Pocket.Id), LowestHere < -Pocket.Depth * Cm + 0.5);
			}
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPocketDropsTest, "PoolToolUE.Pocket.Drops", PtTestFlags)

bool FPtPocketDropsTest::RunTest(const FString& Parameters)
{
	// The golden shots against their tables: a ball below the cloth is inside a pocket's
	// circle; a ball over the rail rides above the rail top; a ball never goes below the
	// floor. Sampled every 2 ms through FPtTrajectory::Sample, as the player does.
	PtTableDemo::FMockGame Mock;
	FString Error;
	if (!TestTrue(TEXT("mock_game.json read: ") + Error, PtTableDemo::LoadMockGame(Mock, Error)))
	{
		return false;
	}
	int32 TotalSamples = 0;
	int32 BelowCloth = 0;
	for (const FString& Name : PtTest::GoldenShotNames())
	{
		FString TableName;
		FPtShotData Shot;
		if (!TestTrue(TEXT("fixture info ") + Name, FixtureTable(Name, TableName)) || !TestTrue(TEXT("fixture shot ") + Name, FPtMockLink::LoadFixtureShot(Name, Shot, Error)))
		{
			continue;
		}
		const FPtTableGeometry* Geometry = Mock.Welcome.TableGeometries.IsSet() ? Mock.Welcome.TableGeometries->Find(TableName) : nullptr;
		if (!TestNotNull(*(TEXT("geometry of ") + TableName), Geometry))
		{
			continue;
		}
		const PtPocket::FShadowScene Scene = PtPocket::MakeShadowScene(*Geometry);
		const double RailTop = Geometry->Box.Top * Cm;
		const double Radius = Geometry->TableType == TEXT("SNOOKER") ? 2.6194 : (Geometry->TableType == TEXT("POCKET") ? 2.8575 : 3.075);
		const double End = Shot.Trajectory->GetEndTime();
		int32 Bad = 0;
		for (int32 Ball = 0; Ball < Shot.Trajectory->NumBalls(); ++Ball)
		{
			for (double Time = 0.0; Time <= End; Time += 0.002)
			{
				const FVector P = Shot.Trajectory->Sample(Ball, Time).Location;
				++TotalSamples;
				const FVector2D Xy(P.X, P.Y);
				bool bInPocket = false;
				for (const PtPocket::FPocketDisc& Pocket : Scene.Pockets)
				{
					bInPocket = bInPocket || FVector2D::Distance(Xy, Pocket.Centre) <= Pocket.Radius + 0.1;
				}
				const double Bottom = P.Z - Radius;
				if (P.Z < Scene.FloorZ + Radius - 0.05)
				{
					++Bad;
					AddError(FString::Printf(TEXT("%s %s t=%.3f: below the floor (z %.2f)"), *Name, *Shot.Trajectory->GetBallId(Ball), Time, P.Z));
				}
				else if (Bottom < -0.05 && Scene.Surface.IsInside(Xy) && !bInPocket)
				{
					++Bad;
					AddError(FString::Printf(TEXT("%s %s t=%.3f: through the cloth at %s"), *Name, *Shot.Trajectory->GetBallId(Ball), Time, *P.ToString()));
				}
				else if (Bottom < -0.05 && !bInPocket && !Scene.Surface.IsInside(Xy) && Scene.Outer.IsInside(Xy))
				{
					++Bad;
					AddError(FString::Printf(TEXT("%s %s t=%.3f: inside the rail at %s"), *Name, *Shot.Trajectory->GetBallId(Ball), Time, *P.ToString()));
				}
				BelowCloth += (Bottom < -0.05 && bInPocket) ? 1 : 0;
				if (Bad > 5)
				{
					break;
				}
			}
		}
		TestEqual(*(Name + TEXT(": samples that break the table")), Bad, 0);
	}
	TestTrue(TEXT("samples seen"), TotalSamples > 1000);
	TestTrue(TEXT("some balls were seen in a pocket"), BelowCloth > 100);
	AddInfo(FString::Printf(TEXT("%d samples, %d of them a ball below the cloth inside a pocket"), TotalSamples, BelowCloth));
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtPocketBallShadowTest, "PoolToolUE.Pocket.BallShadow", PtTestFlags)

bool FPtPocketBallShadowTest::RunTest(const FString& Parameters)
{
	// The ball actor's shadow disc follows the ball. Without Content/ the material is
	// missing and the disc stays hidden (the contract of the tests); with it, the disc is
	// where PtPocket::ComputeContactShadow says, on every move by whoever moves the ball.
	FPtTableGeometry Pool;
	if (!MockTable(*this, TEXT("SEVEN_FOOT_SHOWOOD"), Pool))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();
	TestTrue(TEXT("no scene without a table"), Tables->GetShadowScene() == nullptr);
	Tables->SpawnTable(TEXT("SEVEN_FOOT_SHOWOOD"), Pool);
	const PtPocket::FShadowScene* Scene = Tables->GetShadowScene();
	if (!TestNotNull(TEXT("shadow scene after SpawnTable"), Scene))
	{
		return false;
	}

	FPtBall Ball;
	Ball.Id = TEXT("cue");
	Ball.Radius = 0.028575;
	Ball.Pos = PoolToolCore::PtVector{0.5, 1.0, 0.028575};
	Tables->SyncBalls({Ball});
	APtBallActor* Actor = Tables->FindBall(TEXT("cue"));
	if (!TestNotNull(TEXT("ball"), Actor))
	{
		return false;
	}
	UStaticMeshComponent* Disc = Actor->GetContactShadow();
	if (!TestNotNull(TEXT("contact shadow component"), Disc))
	{
		return false;
	}
	TestEqual(TEXT("no collision"), Disc->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
	TestFalse(TEXT("casts no shadow itself"), Disc->CastShadow);
	TestTrue(TEXT("absolute transform"), Disc->IsUsingAbsoluteLocation() && Disc->IsUsingAbsoluteRotation() && Disc->IsUsingAbsoluteScale());

	const bool bHasMaterial = Cast<UMaterialInstanceDynamic>(Disc->GetMaterial(0)) != nullptr;
	auto Place = [&](double X, double Y, double Z, bool bExpectVisible)
	{
		Actor->SetActorLocation(PtUnits::ToUnrealLocation(PoolToolCore::PtVector{X, Y, Z}));
		const PtPocket::FContactShadow Want = PtPocket::ComputeContactShadow(*Scene, Actor->GetActorLocation(), Actor->GetRadiusCm());
		TestEqual(*FString::Printf(TEXT("rule at %.2f %.2f %.3f"), X, Y, Z), Want.bVisible, bExpectVisible);
		if (bHasMaterial)
		{
			TestEqual(*FString::Printf(TEXT("disc shown at %.2f %.2f %.3f"), X, Y, Z), Actor->IsContactShadowVisible() && Disc->IsVisible(), bExpectVisible);
			if (bExpectVisible)
			{
				TestTrue(TEXT("disc where the rule puts it"), Disc->GetComponentLocation().Equals(Want.Location, 1e-3));
				TestNearlyEqual(TEXT("disc size"), Disc->GetComponentScale().X, Want.Radius * 2.0 / 100.0, 1e-6);
				TestNearlyEqual(TEXT("disc strength"), static_cast<double>(Actor->GetContactShadowStrength()), static_cast<double>(Want.Strength), 1e-6);
			}
		}
		else
		{
			TestFalse(TEXT("no material: the disc stays hidden"), Actor->IsContactShadowVisible());
		}
	};
	Place(0.5, 1.0, 0.028575, true);   // rolling on the cloth
	Place(0.5, 1.0, 0.30, true);       // a jump shot's height
	Place(-0.03, -0.03, -0.05, false); // dropping into the lower left pocket
	Place(-0.08, 1.0, 0.2, false);     // over the rail
	Place(-1.4, 0.6, -0.679, true);    // landed on the floor beside the table
	Place(0.5, 1.0, 0.028575, true);   // back on the cloth

	// What the shadows cost: 16 balls moved over the table, as the player moves them every
	// frame (the shadow follows each move). A gross regression fails; the number is reported.
	TArray<FPtBall> Sixteen;
	for (int32 Index = 0; Index < 16; ++Index)
	{
		FPtBall Extra = Ball;
		Extra.Id = FString::Printf(TEXT("b%d"), Index);
		Extra.Pos = PoolToolCore::PtVector{0.1 + 0.05 * Index, 1.0, 0.028575};
		Sixteen.Add(Extra);
	}
	Tables->SyncBalls(Sixteen);
	const TArray<APtBallActor*> Balls = Tables->GetBalls();
	TArray<double> Costs;
	for (int32 Frame = 0; Frame < 600; ++Frame)
	{
		const double Start = FPlatformTime::Seconds();
		for (int32 Index = 0; Index < Balls.Num(); ++Index)
		{
			const double Rise = 0.5 * (1.0 + FMath::Sin(0.05 * Frame + Index));
			Balls[Index]->SetActorLocation(FVector(100.0 + 5.0 * Index, 20.0 + 0.1 * Frame, 2.8575 + 30.0 * Rise));
		}
		Costs.Add((FPlatformTime::Seconds() - Start) * 1e6);
	}
	double Sum = 0.0;
	for (const double Cost : Costs)
	{
		Sum += Cost;
	}
	Costs.Sort();
	AddInfo(FString::Printf(TEXT("16 balls moved with shadows (%s): mean %.1f us, median %.1f us, p99 %.1f us, max %.1f us over %d frames"),
		bHasMaterial ? TEXT("material present") : TEXT("no material"), Sum / Costs.Num(), Costs[Costs.Num() / 2], Costs[Costs.Num() * 99 / 100], Costs.Last(), Costs.Num()));
	TestTrue(TEXT("moving 16 balls with shadows stays far below a frame"), Sum / Costs.Num() < 2000.0);
	return true;
}

#endif
