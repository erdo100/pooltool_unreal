// Owner: C3 (tables and balls). Tests of the tables and balls (PoolToolUE.Table.*). They run
// headless without Content/: the model tables then fall back to their stand-in, the balls
// to plain spheres; the checks that need the imported assets run only when they exist.

#include "Core/Tests/PtTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Core/PtLaunch.h"
#include "Core/PtUnits.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Mock/PtMockLink.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Table/PtBallActor.h"
#include "Table/PtBallSetData.h"
#include "Table/PtCaromStyle.h"
#include "Table/PtCaromTableBuilder.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableDemo.h"
#include "Table/PtTableMaterials.h"
#include "Table/PtTableSubsystem.h"
#include "Table/Tests/PtGltfReader.h"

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

	/** Every triangle refers to existing vertices, every normal is a unit vector, arrays agree. */
	void CheckSection(FAutomationTestBase& Test, const FString& What, const FPtMeshSection& Section)
	{
		const int32 Num = Section.Vertices.Num();
		Test.TestEqual(What + TEXT(": normals per vertex"), Section.Normals.Num(), Num);
		Test.TestEqual(What + TEXT(": UVs per vertex"), Section.UVs.Num(), Num);
		Test.TestEqual(What + TEXT(": whole triangles"), Section.Triangles.Num() % 3, 0);
		int32 Bad = 0;
		for (const int32 Index : Section.Triangles)
		{
			Bad += (Index < 0 || Index >= Num) ? 1 : 0;
		}
		Test.TestEqual(What + TEXT(": indices in range"), Bad, 0);
		int32 NotUnit = 0;
		for (const FVector& Normal : Section.Normals)
		{
			NotUnit += FMath::Abs(Normal.Size() - 1.0) > 1e-4 ? 1 : 0;
		}
		Test.TestEqual(What + TEXT(": unit normals"), NotUnit, 0);
		// Each triangle faces the side its vertex normals point to (Unreal: Cross(B - A, C - A) points away).
		int32 Backwards = 0;
		for (int32 Index = 0; Index + 2 < Section.Triangles.Num(); Index += 3)
		{
			const int32 A = Section.Triangles[Index];
			const int32 B = Section.Triangles[Index + 1];
			const int32 C = Section.Triangles[Index + 2];
			const FVector Cross = FVector::CrossProduct(Section.Vertices[B] - Section.Vertices[A], Section.Vertices[C] - Section.Vertices[A]);
			const FVector Normal = Section.Normals[A] + Section.Normals[B] + Section.Normals[C];
			Backwards += FVector::DotProduct(Cross, Normal) > 0.0 ? 1 : 0;
		}
		Test.TestEqual(What + TEXT(": triangles facing their normals"), Backwards, 0);
	}

	/** Least-squares circle through points (Kasa), with two passes that drop points off by more than Reject. */
	bool FitCircle(TArray<FVector2D> Points, double Reject, FVector2D& OutCentre, double& OutRadius)
	{
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			if (Points.Num() < 8)
			{
				return false;
			}
			// Normal equations of [2x 2y 1] [cx cy c]' = x^2 + y^2.
			double A[3][3] = {};
			double B[3] = {};
			for (const FVector2D& P : Points)
			{
				const double Row[3] = {2.0 * P.X, 2.0 * P.Y, 1.0};
				const double Rhs = P.X * P.X + P.Y * P.Y;
				for (int32 I = 0; I < 3; ++I)
				{
					for (int32 J = 0; J < 3; ++J)
					{
						A[I][J] += Row[I] * Row[J];
					}
					B[I] += Row[I] * Rhs;
				}
			}
			const double Det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1]) - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0]) + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
			if (FMath::Abs(Det) < 1e-12)
			{
				return false;
			}
			auto Solve = [&](int32 Column)
			{
				double M[3][3];
				FMemory::Memcpy(M, A, sizeof(M));
				for (int32 I = 0; I < 3; ++I)
				{
					M[I][Column] = B[I];
				}
				return (M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0])) / Det;
			};
			OutCentre = FVector2D(Solve(0), Solve(1));
			OutRadius = FMath::Sqrt(FMath::Max(0.0, Solve(2) + OutCentre.SizeSquared()));
			Points.RemoveAll([&](const FVector2D& P) { return FMath::Abs(FVector2D::Distance(P, OutCentre) - OutRadius) > Reject; });
		}
		return true;
	}
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTableStylesTest, "PoolToolUE.Table.Styles", PtTestFlags)

bool FPtTableStylesTest::RunTest(const FString& Parameters)
{
	const TArray<FPtCaromStyle>& Styles = PtCaromStyles::All();
	TestEqual(TEXT("four presets"), Styles.Num(), 4);
	TestEqual(TEXT("the default is tournament"), Styles[0].Id, FName(TEXT("tournament")));
	const TMap<FName, FString> Expected = {
		{FName(TEXT("tournament")), TEXT("Tournament")},
		{FName(TEXT("black_ash_fluted")), TEXT("Black ash, fluted legs")},
		{FName(TEXT("anthracite_curved")), TEXT("Anthracite curved apron")},
		{FName(TEXT("black_frame_v_legs")), TEXT("Black frame, V legs")},
	};
	for (const TPair<FName, FString>& Entry : Expected)
	{
		const FPtCaromStyle* Style = PtCaromStyles::Find(Entry.Key);
		if (TestNotNull(*Entry.Key.ToString(), Style))
		{
			TestEqual(*(Entry.Key.ToString() + TEXT(" display name")), Style->DisplayName, Entry.Value);
			TestTrue(*(Entry.Key.ToString() + TEXT(" cloth known")), PtCaromStyles::ClothColor(Style->DefaultCloth).IsSet());
		}
	}
	TestNull(TEXT("unknown style"), PtCaromStyles::Find(TEXT("nothing")));
	TestEqual(TEXT("tournament comes in blue"), PtCaromStyles::Find(TEXT("tournament"))->DefaultCloth, PtCaromStyles::Blue);
	TestEqual(TEXT("three cloths"), PtCaromStyles::Cloths().Num(), 3);
	TestTrue(TEXT("green cloth"), PtCaromStyles::ClothColor(PtCaromStyles::Green).IsSet());
	const FLinearColor Blue = PtCaromStyles::ClothColor(PtCaromStyles::Blue).GetValue();
	TestTrue(TEXT("tournament blue is blue"), Blue.B > 2.0f * Blue.R && Blue.B > Blue.G);

	FPtTestWorld TestWorld;
	UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();
	TArray<FName> Ids = Tables->GetCaromStyles();
	TestEqual(TEXT("subsystem lists the presets"), Ids.Num(), 4);
	TestEqual(TEXT("first is the default"), Tables->GetCaromStyle(), Ids[0]);
	Tables->SetCaromStyle(TEXT("black_frame_v_legs"));
	TestEqual(TEXT("style set"), Tables->GetCaromStyle(), FName(TEXT("black_frame_v_legs")));
	AddExpectedError(TEXT("unknown carom style"), EAutomationExpectedErrorFlags::Contains, 1);
	Tables->SetCaromStyle(TEXT("no_such_style"));
	TestEqual(TEXT("unknown style ignored"), Tables->GetCaromStyle(), FName(TEXT("black_frame_v_legs")));
	TestEqual(TEXT("display name"), Tables->GetCaromStyleDisplayName(TEXT("anthracite_curved")), FString(TEXT("Anthracite curved apron")));
	TestEqual(TEXT("cloth follows the style"), Tables->GetEffectiveCaromCloth(), PtCaromStyles::Blue);
	Tables->SetCaromStyle(TEXT("black_ash_fluted"));
	TestEqual(TEXT("black ash comes in grey"), Tables->GetEffectiveCaromCloth(), PtCaromStyles::Grey);
	Tables->SetCaromCloth(PtCaromStyles::Green);
	TestEqual(TEXT("green chosen"), Tables->GetEffectiveCaromCloth(), PtCaromStyles::Green);
	AddExpectedError(TEXT("unknown cloth"), EAutomationExpectedErrorFlags::Contains, 1);
	Tables->SetCaromCloth(TEXT("purple"));
	TestEqual(TEXT("unknown cloth ignored"), Tables->GetCaromCloth(), PtCaromStyles::Green);
	Tables->SetCaromCloth(NAME_None);
	TestEqual(TEXT("back to the style's cloth"), Tables->GetEffectiveCaromCloth(), PtCaromStyles::Grey);
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTableCaromBuildTest, "PoolToolUE.Table.CaromBuild", PtTestFlags)

bool FPtTableCaromBuildTest::RunTest(const FString& Parameters)
{
	FPtTableGeometry Geometry;
	if (!MockTable(*this, TEXT("BILLIARD_WIP"), Geometry))
	{
		return false;
	}
	TestTrue(TEXT("carom table is procedural"), Geometry.IsProcedural() && Geometry.Carom.IsSet());
	const double L = Geometry.L * Cm;
	const double W = Geometry.W * Cm;
	const FPtTableBox& Box = Geometry.Box;
	for (const FPtCaromStyle& Style : PtCaromStyles::All())
	{
		const FString Name = Style.Id.ToString();
		const FPtCaromBuild Build = PtCaromTable::Build(Geometry, Style);
		for (int32 Part = 0; Part < PtTablePartCount; ++Part)
		{
			CheckSection(*this, Name + TEXT(" ") + PtTablePartName(static_cast<EPtTablePart>(Part)), Build.Mesh.Parts[Part]);
		}
		for (const EPtTablePart Part : {EPtTablePart::Cloth, EPtTablePart::Rail, EPtTablePart::Diamond, EPtTablePart::Underside, EPtTablePart::Leg, EPtTablePart::Lamp, EPtTablePart::LampLight})
		{
			TestFalse(*FString::Printf(TEXT("%s has %s"), *Name, PtTablePartName(Part)), Build.Mesh[Part].IsEmpty());
		}
		TestTrue(*(Name + TEXT(" has an apron")), !Build.Mesh[EPtTablePart::Apron].IsEmpty() || !Build.Mesh[EPtTablePart::RailEdge].IsEmpty());

		// Heights from the geometry.
		TestNearlyEqual(*(Name + TEXT(" rail top")), Build.RailTopZ, Geometry.Carom->RailTop * Cm, 1e-9);
		TestNearlyEqual(*(Name + TEXT(" floor")), Build.FloorZ, -Geometry.Height * Cm, 1e-9);
		TestNearlyEqual(*(Name + TEXT(" rail top surface")), Build.Mesh[EPtTablePart::Rail].GetBounds().Max.Z, Build.RailTopZ, 1e-9);
		TestNearlyEqual(*(Name + TEXT(" lamp at lights_height")), Build.LampZ, Geometry.LightsHeight * Cm, 1e-9);

		// The base stands on the floor and nothing goes through it.
		FBox Base(ForceInit);
		for (const EPtTablePart Part : {EPtTablePart::Leg, EPtTablePart::LegTrim, EPtTablePart::Foot, EPtTablePart::Skirt})
		{
			Base += Build.Mesh[Part].GetBounds();
		}
		TestNearlyEqual(*(Name + TEXT(" base reaches the floor")), Base.Min.Z, Build.FloorZ, 1e-6);
		TestTrue(*(Name + TEXT(" stands on 4 or more points")), Build.FloorContacts.Num() >= 4);
		for (const FVector& Contact : Build.FloorContacts)
		{
			TestNearlyEqual(*(Name + TEXT(" contact on the floor")), Contact.Z, Build.FloorZ, 1e-9);
		}

		// The frame is close to the server's box (it bounces balls that leave the table).
		TestTrue(*FString::Printf(TEXT("%s outer %s within 6 cm of the box"), *Name, *Build.Outer.ToString()),
			FMath::Abs(Build.Outer.Min.X - Box.YMin * Cm) < 6.0 && FMath::Abs(Build.Outer.Max.X - Box.YMax * Cm) < 6.0
				&& FMath::Abs(Build.Outer.Min.Y - Box.XMin * Cm) < 6.0 && FMath::Abs(Build.Outer.Max.Y - Box.XMax * Cm) < 6.0);

		// Diamonds: 7 on each long rail, 3 on each short rail, where the server says.
		const FPtDiamonds& Diamonds = *Geometry.Diamonds;
		TestEqual(*(Name + TEXT(" diamonds")), Build.Diamonds.Num(), 2 * (Diamonds.Long.Num() + Diamonds.Short.Num()));
		int32 Misplaced = 0;
		for (int32 Index = 0; Index < Diamonds.Long.Num(); ++Index)
		{
			const FVector& Left = Build.Diamonds[2 * Index];
			const FVector& Right = Build.Diamonds[2 * Index + 1];
			Misplaced += FMath::Abs(Left.X - Diamonds.Long[Index] * Cm) > 1e-9 || FMath::Abs(Left.Y + Build.DiamondOffset) > 1e-9 ? 1 : 0;
			Misplaced += FMath::Abs(Right.X - Diamonds.Long[Index] * Cm) > 1e-9 || FMath::Abs(Right.Y - (W + Build.DiamondOffset)) > 1e-9 ? 1 : 0;
		}
		const int32 First = 2 * Diamonds.Long.Num();
		for (int32 Index = 0; Index < Diamonds.Short.Num(); ++Index)
		{
			const FVector& Head = Build.Diamonds[First + 2 * Index];
			const FVector& Foot = Build.Diamonds[First + 2 * Index + 1];
			Misplaced += FMath::Abs(Head.Y - Diamonds.Short[Index] * Cm) > 1e-9 || FMath::Abs(Head.X + Build.DiamondOffset) > 1e-9 ? 1 : 0;
			Misplaced += FMath::Abs(Foot.Y - Diamonds.Short[Index] * Cm) > 1e-9 || FMath::Abs(Foot.X - (L + Build.DiamondOffset)) > 1e-9 ? 1 : 0;
		}
		TestEqual(*(Name + TEXT(" diamonds where the server says")), Misplaced, 0);
		const double CushionWidth = Geometry.CushionWidth.GetValue() * Cm;
		TestTrue(*FString::Printf(TEXT("%s diamonds on the rail top (offset %.2f cm)"), *Name, Build.DiamondOffset),
			Build.DiamondOffset > CushionWidth && Build.DiamondOffset < CushionWidth + Style.RailWidth * Cm);
		AddInfo(FString::Printf(TEXT("%s: %d triangles, outer %.1f x %.1f cm, diamonds %.2f cm outside the cushion line"), *Name,
			Build.Mesh.NumTriangles(), Build.Outer.GetSize().X, Build.Outer.GetSize().Y, Build.DiamondOffset));
	}
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTableCushionProfileTest, "PoolToolUE.Table.CushionProfile", PtTestFlags)

bool FPtTableCushionProfileTest::RunTest(const FString& Parameters)
{
	FPtTableGeometry Geometry;
	if (!MockTable(*this, TEXT("BILLIARD_WIP"), Geometry))
	{
		return false;
	}
	const double L = Geometry.L * Cm;
	const double W = Geometry.W * Cm;
	const FPtCaromBuild Build = PtCaromTable::Build(Geometry, PtCaromStyles::All()[0]);
	const FPtMeshSection& Cloth = Build.Mesh[EPtTablePart::Cloth];

	// Every point of the server's profile is in the mesh, exactly, at the four corners of its
	// ring; the straight sides run between them, so each side lies at the profile's distance.
	for (const FVector2D& Point : Geometry.Carom->CushionProfile)
	{
		const double D = Point.X * Cm;
		const double Z = Point.Y * Cm;
		const FString What = FString::Printf(TEXT("profile point (%.4f, %.4f) m"), Point.X, Point.Y);
		for (const FVector& Corner : {FVector(-D, -D, Z), FVector(L + D, -D, Z), FVector(-D, W + D, Z), FVector(L + D, W + D, Z)})
		{
			bool bFound = false;
			for (const FVector& V : Cloth.Vertices)
			{
				bFound |= V.Equals(Corner, 1e-9);
			}
			TestTrue(What + TEXT(" at ") + Corner.ToString(), bFound);
		}
	}
	// The cushion is made of nothing else: every raised cloth vertex sits at a profile point's
	// distance outside the playing surface and at that point's height.
	int32 OffProfile = 0;
	for (const FVector& V : Cloth.Vertices)
	{
		if (V.Z <= 1e-9)
		{
			continue;
		}
		const double D = FMath::Max(FMath::Max(-V.X, V.X - L), FMath::Max(-V.Y, V.Y - W));
		bool bOnProfile = false;
		for (const FVector2D& Point : Geometry.Carom->CushionProfile)
		{
			bOnProfile |= FMath::Abs(D - Point.X * Cm) < 1e-9 && FMath::Abs(V.Z - Point.Y * Cm) < 1e-9;
		}
		OffProfile += bOnProfile ? 0 : 1;
	}
	TestEqual(TEXT("cushion vertices only at the profile's points"), OffProfile, 0);

	// Nothing of the cushions reaches over the playing surface, and its height is the server's.
	int32 Inside = 0;
	double Top = 0.0;
	for (const FVector& V : Cloth.Vertices)
	{
		Inside += (V.Z > 1e-9 && V.X > 1e-9 && V.X < L - 1e-9 && V.Y > 1e-9 && V.Y < W - 1e-9) ? 1 : 0;
		Top = FMath::Max(Top, V.Z);
	}
	TestEqual(TEXT("no cushion vertex over the playing surface"), Inside, 0);
	double ProfileTop = 0.0;
	for (const FVector2D& Point : Geometry.Carom->CushionProfile)
	{
		ProfileTop = FMath::Max(ProfileTop, Point.Y * Cm);
	}
	TestNearlyEqual(TEXT("cushion height"), Top, ProfileTop, 1e-9);
	// The nose (contact point of the balls) sits at cushion_height on the cushion line.
	TestNearlyEqual(TEXT("nose height from the profile"), Geometry.Carom->CushionProfile[2].Y, Geometry.CushionHeight.GetValue(), 1e-12);

	// The cushions' corners are mitred: the face corners are exactly the playing surface's.
	for (const FVector2D& Corner : {FVector2D(0, 0), FVector2D(L, 0), FVector2D(0, W), FVector2D(L, W)})
	{
		bool bFound = false;
		for (const FVector& V : Cloth.Vertices)
		{
			bFound |= FVector2D(V.X, V.Y).Equals(Corner, 1e-9) && V.Z > 1.0;
		}
		TestTrue(*FString::Printf(TEXT("sharp cushion corner at %s"), *Corner.ToString()), bFound);
	}
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTableSpawnTest, "PoolToolUE.Table.Spawn", PtTestFlags)

bool FPtTableSpawnTest::RunTest(const FString& Parameters)
{
	FPtTableGeometry Carom;
	FPtTableGeometry Pool;
	FPtTableGeometry Snooker;
	if (!MockTable(*this, TEXT("BILLIARD_WIP"), Carom) || !MockTable(*this, TEXT("SEVEN_FOOT_SHOWOOD"), Pool) || !MockTable(*this, TEXT("SNOOKER_GENERIC"), Snooker))
	{
		return false;
	}
	FPtTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();

	// The level's floor and lamp, as build_level.py makes them.
	AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>(FVector(10.0, 20.0, -50.0), FRotator::ZeroRotator);
	Floor->Tags.Add(TEXT("PtFloor"));
	Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	AStaticMeshActor* Lamp = World->SpawnActor<AStaticMeshActor>(FVector(0.0, 0.0, 150.0), FRotator::ZeroRotator);
	Lamp->Tags.Add(TEXT("PtLamp"));

	APtTableActor* Table = Tables->SpawnTable(TEXT("BILLIARD_WIP"), Carom);
	if (!TestNotNull(TEXT("carom table"), Table))
	{
		return false;
	}
	TestTrue(TEXT("table at the origin"), Table->GetActorLocation().IsZero() && Table->GetActorRotation().IsZero());
	TestTrue(TEXT("procedural"), Table->IsProcedural() && !Table->IsStandIn());
	TestEqual(TEXT("built in the default style"), Table->GetStyleId(), FName(TEXT("tournament")));
	TestTrue(TEXT("playing surface"), Table->GetPlayingSurface().Min.IsZero() && Table->GetPlayingSurface().Max.Equals(FVector2D(284.0, 142.0), 1e-9));
	TestEqual(TEXT("no pockets"), Table->GetPocketLocations().Num(), 0);
	TestTrue(TEXT("mesh sections"), Table->GetCaromMesh()->GetNumSections() > 5);
	TestTrue(TEXT("lamp sections"), Table->GetLampMesh()->GetNumSections() >= 2);
	TestFalse(TEXT("the lamp casts no shadow"), Table->GetLampMesh()->CastShadow);
	TestNearlyEqual(TEXT("floor at -100 height"), Floor->GetActorLocation().Z, -Carom.Height * Cm, 1e-6);
	TestTrue(TEXT("floor under the table's centre"), FVector2D(Floor->GetActorLocation()).Equals(FVector2D(142.0, 71.0), 1e-6));
	TestNearlyEqual(TEXT("lamp light just under the lamp"), Lamp->GetActorLocation().Z, Carom.LightsHeight * Cm - 2.0, 1e-6);
	TestTrue(TEXT("geometry kept"), Tables->GetGeometry().IsSet() && Tables->GetGeometry()->TableType == TEXT("BILLIARD"));

	// Styles rebuild the shown table.
	for (const FName Style : Tables->GetCaromStyles())
	{
		Tables->SetCaromStyle(Style);
		TestEqual(*(TEXT("rebuilt in ") + Style.ToString()), Table->GetStyleId(), Style);
		TestNotNull(TEXT("build kept"), Table->GetCaromBuild());
	}
	const int32 Sections = Table->GetCaromMesh()->GetNumSections();
	Tables->SetCaromCloth(PtCaromStyles::Green);
	TestEqual(TEXT("same sections after a cloth change"), Table->GetCaromMesh()->GetNumSections(), Sections);

	// Pool and snooker: the imported model when Content/ has it, else a stand-in with pockets.
	for (const TPair<FString, FPtTableGeometry*>& Entry : TArray<TPair<FString, FPtTableGeometry*>>{{TEXT("SEVEN_FOOT_SHOWOOD"), &Pool}, {TEXT("SNOOKER_GENERIC"), &Snooker}})
	{
		Table = Tables->SpawnTable(Entry.Key, *Entry.Value);
		if (!TestNotNull(*Entry.Key, Table))
		{
			continue;
		}
		const bool bAsset = PtTableMaterials::LoadIfExists(APtTableActor::ModelPath(*Entry.Value->Model)) != nullptr;
		TestEqual(*(Entry.Key + TEXT(" stand-in only without the asset")), Table->IsStandIn(), !bAsset);
		if (bAsset)
		{
			TestNotNull(*(Entry.Key + TEXT(" model mesh")), Table->GetModelMesh()->GetStaticMesh().Get());
			TestEqual(*(Entry.Key + TEXT(" no procedural sections")), Table->GetCaromMesh()->GetNumSections(), 0);
		}
		const TMap<FString, FVector> Pockets = Table->GetPocketLocations();
		TestEqual(*(Entry.Key + TEXT(" six pockets")), Pockets.Num(), 6);
		for (const FPtPocket& Pocket : Entry.Value->Pockets)
		{
			const FVector* Found = Pockets.Find(Pocket.Id);
			TestTrue(*(Entry.Key + TEXT(" pocket ") + Pocket.Id), Found != nullptr && Found->Equals(PtUnits::ToUnrealLocation(Pocket.Center), 1e-9));
		}
		TestNearlyEqual(*(Entry.Key + TEXT(" floor")), Floor->GetActorLocation().Z, -Entry.Value->Height * Cm, 1e-6);
	}
	Tables->ClearTable();
	TestNull(TEXT("table cleared"), Tables->GetTable());
	TestFalse(TEXT("geometry cleared"), Tables->GetGeometry().IsSet());
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTableBallsTest, "PoolToolUE.Table.Balls", PtTestFlags)

bool FPtTableBallsTest::RunTest(const FString& Parameters)
{
	FPtTestWorld TestWorld;
	UPtTableSubsystem* Tables = TestWorld.Get()->GetSubsystem<UPtTableSubsystem>();

	auto MakeBall = [](const TCHAR* Id, double X, double Y, const TCHAR* Set, double Radius)
	{
		FPtBall Ball;
		Ball.Id = Id;
		Ball.Pos = PoolToolCore::PtVector{X, Y, Radius};
		Ball.Radius = Radius;
		if (Set != nullptr)
		{
			Ball.BallSet = FString(Set);
		}
		return Ball;
	};
	TArray<FPtBall> State = {MakeBall(TEXT("white"), 0.71, 0.71, TEXT("billiard"), 0.03075), MakeBall(TEXT("yellow"), 0.88, 0.85, TEXT("billiard"), 0.03075),
		MakeBall(TEXT("red"), 0.71, 2.13, TEXT("billiard"), 0.03075)};
	Tables->SyncBalls(State);
	TestEqual(TEXT("three balls"), Tables->GetBalls().Num(), 3);
	APtBallActor* Red = Tables->FindBall(TEXT("red"));
	if (!TestNotNull(TEXT("red"), Red))
	{
		return false;
	}
	TestTrue(TEXT("red where PtUnits says"), Red->GetActorLocation().Equals(FVector(213.0, 71.0, 3.075), 1e-9));
	TestNearlyEqual(TEXT("radius"), Red->GetRadiusCm(), 3.075, 1e-12);
	// The mesh is scaled so its x extent is the diameter, whatever model draws it.
	UStaticMeshComponent* Mesh = Red->GetMesh();
	if (TestNotNull(TEXT("mesh"), Mesh) && TestNotNull(TEXT("static mesh"), Mesh->GetStaticMesh().Get()))
	{
		const double ModelRadius = Mesh->GetStaticMesh()->GetBounds().BoxExtent.X;
		TestNearlyEqual(TEXT("mesh scaled to the radius"), ModelRadius * Mesh->GetRelativeScale3D().X, 3.075, 1e-4);
		TestEqual(TEXT("model only with Content/"), Red->HasModel(), PtTableMaterials::LoadIfExists(UPtBallSetData::AssetPath(TEXT("billiard"))) != nullptr);
	}
	const FQuat Turn = Mesh->GetRelativeRotation().Quaternion();
	TestTrue(TEXT("each ball's model is turned its own way"), !Turn.Equals(Tables->FindBall(TEXT("white"))->GetMesh()->GetRelativeRotation().Quaternion(), 1e-6));

	// Move, pocket, remove.
	State[2].Pos = PoolToolCore::PtVector{0.5, 1.0, 0.03075};
	State[1].bOnTable = false;
	State.RemoveAt(0);
	Tables->SyncBalls(State);
	TestEqual(TEXT("the same red actor"), Tables->FindBall(TEXT("red")), Red);
	TestTrue(TEXT("red moved"), Red->GetActorLocation().Equals(FVector(100.0, 50.0, 3.075), 1e-9));
	TestTrue(TEXT("yellow hidden"), Tables->FindBall(TEXT("yellow"))->IsHidden() && !Tables->FindBall(TEXT("yellow"))->IsOnTable());
	TestNull(TEXT("white gone"), Tables->FindBall(TEXT("white")));

	// A ball without a set draws pooltool's fallback; a radius change resets the ball.
	Tables->SyncBalls({MakeBall(TEXT("cue"), 0.3, 0.3, nullptr, 0.028575)});
	APtBallActor* Cue = Tables->FindBall(TEXT("cue"));
	if (TestNotNull(TEXT("cue without a set"), Cue))
	{
		TestFalse(TEXT("no set"), Cue->GetBallSet().IsSet());
		TestNearlyEqual(TEXT("cue radius"), Cue->GetRadiusCm(), 2.8575, 1e-12);
	}
	TestEqual(TEXT("only the cue left"), Tables->GetBalls().Num(), 1);

	// Viewer: balls of a shot in a group, at t = 0 of its trajectory.
	FPtShotData Shot;
	FString Error;
	if (!TestTrue(TEXT("threecushion_spin ") + Error, FPtMockLink::LoadFixtureShot(TEXT("threecushion_spin"), Shot, Error)))
	{
		return false;
	}
	const FPtTrajectory& Trajectory = *Shot.Trajectory;
	TArray<FPtShotBall> ShotBalls;
	for (int32 Index = 0; Index < Trajectory.NumBalls(); ++Index)
	{
		FPtShotBall Ball;
		Ball.Id = Trajectory.GetBallId(Index);
		Ball.Radius = 0.03075;
		Ball.BallSet = FString(TEXT("billiard"));
		ShotBalls.Add(Ball);
	}
	TMap<FString, TWeakObjectPtr<AActor>> Actors = Tables->SpawnShotBalls(ShotBalls, Trajectory, 1);
	TestEqual(TEXT("one actor per ball"), Actors.Num(), ShotBalls.Num());
	for (int32 Index = 0; Index < Trajectory.NumBalls(); ++Index)
	{
		const FString& Id = Trajectory.GetBallId(Index);
		APtBallActor* Ball = Tables->FindBall(Id, 1);
		TestTrue(*(Id + TEXT(" in group 1 at t = 0")), Ball != nullptr && Actors.FindRef(Id).Get() == Ball && Ball->GetActorLocation().Equals(Trajectory.Sample(Index, 0.0).Location, 1e-6));
	}
	TestEqual(TEXT("group 0 untouched"), Tables->GetBalls(0).Num(), 1);
	Tables->SpawnShotBalls(ShotBalls, Trajectory, 1);
	TestEqual(TEXT("a second shot in the group replaces the first"), Tables->GetBalls(1).Num(), ShotBalls.Num());
	Tables->ClearBalls();
	TestEqual(TEXT("cleared"), Tables->GetBalls(0).Num() + Tables->GetBalls(1).Num(), 0);
	return true;
}

// ---------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPtTableModelPocketsTest, "PoolToolUE.Table.ModelPockets", PtTestFlags)

bool FPtTableModelPocketsTest::RunTest(const FString& Parameters)
{
	// The pockets of pooltool's table models are the holes in their slates. Fit a circle to
	// each hole's edge (in the world frame of WAVE_C.md, through CONTRACT.md 4.4) and compare
	// it with the server's pockets (FPtTableGeometry::Pockets, pooltool's specs).
	constexpr double CentreTolerance = 0.1;  // cm
	constexpr double RadiusTolerance = 0.1;  // cm
	for (const TCHAR* Name : {TEXT("SEVEN_FOOT_SHOWOOD"), TEXT("SNOOKER_GENERIC")})
	{
		FPtTableGeometry Geometry;
		if (!MockTable(*this, Name, Geometry) || !TestTrue(TEXT("has a model"), Geometry.Model.IsSet()))
		{
			continue;
		}
		const FString Model = *Geometry.Model;
		const FString Folder = FPaths::Combine(PtLaunch::GetRepositoryRoot(), TEXT("pooltool/models/table"), Model);
		FString Path = FPaths::Combine(Folder, Model + TEXT("_pbr.glb"));
		if (!FPaths::FileExists(Path))
		{
			Path = FPaths::Combine(Folder, Model + TEXT(".glb"));
		}
		TArray<FPtGltfNodeMesh> Meshes;
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("read %s: %s"), *Path, *Error), PtGltf::ReadMeshes(Path, Meshes, Error)))
		{
			continue;
		}
		// The slate's top surface, in Unreal centimetres; and the whole model's bounds.
		TArray<FVector> Slate;
		FBox ModelBounds(ForceInit);
		for (const FPtGltfNodeMesh& Mesh : Meshes)
		{
			const bool bSlate = Mesh.Name.Equals(TEXT("slate"), ESearchCase::IgnoreCase);
			const bool bShadow = Mesh.Name.Contains(TEXT("shadow")) || Mesh.Name == TEXT("cushion_short.001");
			for (const FVector& Point : Mesh.Positions)
			{
				const FVector P = PtGltf::ToPooltool(Point);
				const FVector World = PtUnits::ToUnrealLocation(PoolToolCore::PtVector{P.X, P.Y, P.Z});
				if (!bShadow)
				{
					ModelBounds += World;
				}
				if (bSlate && FMath::Abs(World.Z) < 0.05)
				{
					Slate.Add(World);
				}
			}
		}
		if (!TestTrue(*(Model + TEXT(" has a slate")), Slate.Num() > 50))
		{
			continue;
		}
		const FPtTableBox& Box = Geometry.Box;
		TestTrue(*FString::Printf(TEXT("%s bounds %s equal the server's box"), *Model, *ModelBounds.ToString()),
			FMath::Abs(ModelBounds.Min.X - Box.YMin * Cm) < 0.01 && FMath::Abs(ModelBounds.Max.X - Box.YMax * Cm) < 0.01
				&& FMath::Abs(ModelBounds.Min.Y - Box.XMin * Cm) < 0.01 && FMath::Abs(ModelBounds.Max.Y - Box.XMax * Cm) < 0.01
				&& FMath::Abs(ModelBounds.Max.Z - Box.Top * Cm) < 0.01);

		double WorstCentre = 0.0;
		double WorstRadius = 0.0;
		for (const FPtPocket& Pocket : Geometry.Pockets)
		{
			const FVector Centre = PtUnits::ToUnrealLocation(Pocket.Center);
			const double Radius = Pocket.Radius * Cm;
			// The hole's edge, relative to the server's centre (keeps the fit well conditioned).
			TArray<FVector2D> Edge;
			for (const FVector& P : Slate)
			{
				const FVector2D Relative = FVector2D(P) - FVector2D(Centre);
				if (Relative.Size() > 0.6 * Radius && Relative.Size() < 1.4 * Radius)
				{
					Edge.Add(Relative);
				}
			}
			FVector2D FitCentre;
			double FitRadius = 0.0;
			if (!TestTrue(*FString::Printf(TEXT("%s pocket %s: circle fit through %d points"), *Model, *Pocket.Id, Edge.Num()), FitCircle(Edge, 0.2, FitCentre, FitRadius)))
			{
				continue;
			}
			FitCentre += FVector2D(Centre);
			const double CentreError = FVector2D::Distance(FitCentre, FVector2D(Centre));
			const double RadiusError = FMath::Abs(FitRadius - Radius);
			WorstCentre = FMath::Max(WorstCentre, CentreError);
			WorstRadius = FMath::Max(WorstRadius, RadiusError);
			TestTrue(*FString::Printf(TEXT("%s pocket %s centre %s within %.2f cm of the server's %s (%.3f)"), *Model, *Pocket.Id, *FitCentre.ToString(), CentreTolerance,
						 *FVector2D(Centre).ToString(), CentreError), CentreError <= CentreTolerance);
			TestTrue(*FString::Printf(TEXT("%s pocket %s radius %.3f within %.2f cm of the server's %.3f"), *Model, *Pocket.Id, FitRadius, RadiusTolerance, Radius),
				RadiusError <= RadiusTolerance);
		}
		AddInfo(FString::Printf(TEXT("%s: %d pockets, worst centre %.3f cm, worst radius %.3f cm"), *Model, Geometry.Pockets.Num(), WorstCentre, WorstRadius));

		// The imported asset (when Content/ has it) is in the same frame: equal bounds.
		if (UStaticMesh* Asset = Cast<UStaticMesh>(PtTableMaterials::LoadIfExists(APtTableActor::ModelPath(Model))))
		{
			const FBox AssetBounds = Asset->GetBoundingBox();
			TestTrue(*FString::Printf(TEXT("%s asset bounds %s equal the glTF's %s"), *Model, *AssetBounds.ToString(), *ModelBounds.ToString()),
				AssetBounds.Min.Equals(ModelBounds.Min, 0.05) && AssetBounds.Max.Equals(ModelBounds.Max, 0.05));
		}
		else
		{
			AddInfo(FString::Printf(TEXT("%s: no imported asset in this worktree; only the glTF file was checked"), *Model));
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
