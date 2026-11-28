// Owner: C4 (cue and cue collision).

#include "Cue/PtCueActor.h"

#include "Components/StaticMeshComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace PtCueModel
{
	/** Where the import script puts the models (Scripts/import_cue_models.py). */
	// Interchange scales the glTF to centimetres and keeps its x axis: the imported meshes already lie
	// along +X with the tip at the origin (bounds logged by the import script), so they need no
	// transform. The snooker cue comes as five parts that share one frame.
	const TCHAR* const PoolMeshes[] = {TEXT("/Game/PoolTool/Cue/Pool/cue/StaticMeshes/cue.cue")};
	const TCHAR* const SnookerMeshes[] = {
		TEXT("/Game/PoolTool/Cue/Snooker/cue/StaticMeshes/cue_tip.cue_tip"),
		TEXT("/Game/PoolTool/Cue/Snooker/cue/StaticMeshes/cue_ferrule.cue_ferrule"),
		TEXT("/Game/PoolTool/Cue/Snooker/cue/StaticMeshes/cue_shaft.cue_shaft"),
		TEXT("/Game/PoolTool/Cue/Snooker/cue/StaticMeshes/cue_ring.cue_ring"),
		TEXT("/Game/PoolTool/Cue/Snooker/cue/StaticMeshes/cue_handle.cue_handle"),
	};
}

TArray<FString> APtCueActor::GetModelPaths()
{
	TArray<FString> Paths;
	for (const TCHAR* Path : PtCueModel::PoolMeshes)
	{
		Paths.Add(Path);
	}
	for (const TCHAR* Path : PtCueModel::SnookerMeshes)
	{
		Paths.Add(Path);
	}
	return Paths;
}

APtCueActor::APtCueActor()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	FallbackMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("FallbackMesh"));
	FallbackMesh->SetupAttachment(Root);
	FallbackMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FallbackMesh->SetVisibility(false);
}

void APtCueActor::BeginPlay()
{
	Super::BeginPlay();
}

double APtCueActor::PullbackForSpeed(double V0)
{
	return FMath::Clamp(0.06 + 0.035 * V0, 0.08, 0.40);
}

FVector APtCueActor::GetButtLocation() const
{
	return GetActorLocation() + GetActorForwardVector() * (Specs.ModelLength * PoolToolCore::CentimetresPerMetre);
}

void APtCueActor::BuildModel()
{
	// The model is chosen once per cue kind; a different kind (snooker) rebuilds it.
	if (bModelBuilt && bSnookerModel == Specs.bSnooker)
	{
		return;
	}
	bModelBuilt = true;
	bSnookerModel = Specs.bSnooker;

	for (UStaticMeshComponent* Old : ModelMeshes)
	{
		if (Old != nullptr)
		{
			Old->DestroyComponent();
		}
	}
	ModelMeshes.Reset();

	TArray<UStaticMesh*> Meshes;
	const auto Gather = [&Meshes](const TCHAR* const* Paths, int32 Count)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Paths[Index], nullptr, LOAD_Quiet | LOAD_NoWarn);
			if (Mesh == nullptr)
			{
				Meshes.Reset();
				return;
			}
			Meshes.Add(Mesh);
		}
	};
	if (Specs.bSnooker)
	{
		Gather(PtCueModel::SnookerMeshes, UE_ARRAY_COUNT(PtCueModel::SnookerMeshes));
	}
	else
	{
		Gather(PtCueModel::PoolMeshes, UE_ARRAY_COUNT(PtCueModel::PoolMeshes));
	}
	if (Meshes.Num() > 0)
	{
		for (UStaticMesh* Mesh : Meshes)
		{
			UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
			Part->SetStaticMesh(Mesh);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->SetupAttachment(Root);
			Part->RegisterComponent();
			ModelMeshes.Add(Part);
		}
		FallbackMesh->SetVisibility(false);
		bUsingImportedModel = true;
		return;
	}

	static bool bWarned = false;
	if (!bWarned)
	{
		bWarned = true;
		UE_LOG(LogPoolTool, Warning, TEXT("[Cue] no imported cue model under /Game/PoolTool/Cue (run ue\\tools\\rebuild_assets.ps1); using a procedural stick"));
	}
	bUsingImportedModel = false;
	BuildFallbackMesh(Specs);
}

void APtCueActor::BuildFallbackMesh(const PtCue::FCueSpecs& InSpecs)
{
	FallbackMesh->ClearAllMeshSections();
	FallbackMaterials.Reset();

	constexpr int32 Sides = 24;
	const double LengthCm = InSpecs.ModelLength * PoolToolCore::CentimetresPerMetre;
	const double TipRadiusCm = InSpecs.ShaftRadiusAtTip * PoolToolCore::CentimetresPerMetre;
	const double ButtRadiusCm = InSpecs.ShaftRadiusAtButt * PoolToolCore::CentimetresPerMetre;
	const auto RadiusAt = [&](double X) { return TipRadiusCm + (ButtRadiusCm - TipRadiusCm) * X / LengthCm; };

	struct FBand
	{
		double From;
		double To;
		FLinearColor Colour;
	};
	// Chalked tip, light shaft, dark butt.
	const FBand Bands[] = {
		{0.0, 1.2, FLinearColor(0.10f, 0.25f, 0.65f)},
		{1.2, 0.60 * LengthCm, FLinearColor(0.75f, 0.60f, 0.38f)},
		{0.60 * LengthCm, LengthCm, FLinearColor(0.10f, 0.07f, 0.05f)},
	};

	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), nullptr,
		LOAD_Quiet | LOAD_NoWarn);

	int32 Section = 0;
	for (const FBand& Band : Bands)
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<int32> Triangles;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colours;
		TArray<FProcMeshTangent> Tangents;
		for (int32 Ring = 0; Ring < 2; ++Ring)
		{
			const double X = Ring == 0 ? Band.From : Band.To;
			const double Radius = RadiusAt(X);
			for (int32 Side = 0; Side <= Sides; ++Side)
			{
				const double Angle = 2.0 * PI * Side / Sides;
				const FVector Radial(0.0, FMath::Cos(Angle), FMath::Sin(Angle));
				Vertices.Add(FVector(X, 0.0, 0.0) + Radial * Radius);
				Normals.Add(Radial);
				UVs.Add(FVector2D(X / LengthCm, double(Side) / Sides));
			}
		}
		const int32 Stride = Sides + 1;
		for (int32 Side = 0; Side < Sides; ++Side)
		{
			const int32 A = Side;
			const int32 B = Side + 1;
			const int32 C = Stride + Side;
			const int32 D = Stride + Side + 1;
			Triangles.Append({A, C, B, B, C, D});
		}
		FallbackMesh->CreateMeshSection_LinearColor(Section, Vertices, Triangles, Normals, UVs, Colours, Tangents, false);
		if (Base != nullptr)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
			Material->SetVectorParameterValue(TEXT("Color"), Band.Colour);
			FallbackMesh->SetMaterial(Section, Material);
			FallbackMaterials.Add(Material);
		}
		++Section;
	}
	FallbackMesh->SetVisibility(true);
}

void APtCueActor::ApplyStroke(const FPtStroke& InStroke, const FVector& InBallLocation, double InBallRadiusCm, const PtCue::FCueSpecs& InSpecs)
{
	Stroke = InStroke;
	BallLocation = InBallLocation;
	BallRadiusCm = InBallRadiusCm;
	Specs = InSpecs;
	bHasStroke = true;

	// A new stroke ends a running animation and puts the stick at the ball.
	Phase = EPhase::Idle;
	PhaseTime = 0.0;
	StrokeOffset = 0.0;
	ContactCallback = nullptr;

	BuildModel();
	UpdatePose();
}

void APtCueActor::UpdatePose()
{
	if (!bHasStroke)
	{
		return;
	}
	const PoolToolCore::PtVector Centre = PtUnits::ToPooltoolPosition(BallLocation);
	Pose = PtCue::ComputePose(Centre, BallRadiusCm / PoolToolCore::CentimetresPerMetre, Stroke.PhiDegrees,
		FMath::Clamp(Stroke.ThetaDegrees, 0.0, 90.0), Stroke.A, Stroke.B, Specs, StrokeOffset);
	const FVector Axis = PtUnits::ToUnrealDirection(Pose.Axis);
	const FVector Up = PtUnits::ToUnrealDirection(Pose.Up);
	SetActorLocationAndRotation(PtUnits::ToUnrealLocation(Pose.Tip), FRotationMatrix::MakeFromXZ(Axis, Up).ToQuat());
}

void APtCueActor::SetDrawBack(double Metres)
{
	if (IsStriking() || !bHasStroke)
	{
		return;
	}
	Phase = EPhase::Idle;
	StrokeOffset = FMath::Max(Metres, 0.0);
	UpdatePose();
}

void APtCueActor::BeginStrike(const FPtStroke& InStroke, TFunction<void()> OnContact)
{
	if (ContactCallback)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Cue] a strike was still running; its contact is reported now"));
		FinishContact();
	}
	if (!bHasStroke)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[Cue] strike without a stroke posed; reporting the contact at once"));
		if (OnContact)
		{
			OnContact();
		}
		return;
	}
	Stroke = InStroke;
	const double V0 = FMath::Max(InStroke.V0, 0.1);
	Pullback = PullbackForSpeed(V0);
	// The stick accelerates evenly (offset = Pullback * (1 - (t / T)^2)), so its speed at
	// the ball, 2 * Pullback / T, is V0.
	ForwardSeconds = FMath::Max(2.0 * Pullback / V0, 0.02);
	FollowThroughOffset = -FMath::Min(0.03, 0.01 + 0.003 * V0);
	ContactCallback = MoveTemp(OnContact);
	if (!ContactCallback)
	{
		ContactCallback = [] {};
	}
	Phase = EPhase::DrawBack;
	PhaseTime = 0.0;
	StrokeOffset = 0.0;
	UpdatePose();
}

void APtCueActor::FinishContact()
{
	TFunction<void()> Callback = MoveTemp(ContactCallback);
	ContactCallback = nullptr;
	if (Callback)
	{
		Callback();
	}
}

void APtCueActor::StepStrike(double DeltaSeconds)
{
	if (Phase == EPhase::Idle || Phase == EPhase::Holding)
	{
		return;
	}
	double Remaining = FMath::Max(DeltaSeconds, 0.0);
	const auto Smooth = [](double X) { return X * X * (3.0 - 2.0 * X); };

	// Phases hand their left-over time to the next one, so one long step runs the whole strike.
	for (int32 Guard = 0; Guard < 8 && Phase != EPhase::Idle && Phase != EPhase::Holding; ++Guard)
	{
		double Duration = 0.0;
		switch (Phase)
		{
		case EPhase::DrawBack: Duration = DrawBackSeconds; break;
		case EPhase::Pause: Duration = PauseSeconds; break;
		case EPhase::Forward: Duration = ForwardSeconds; break;
		case EPhase::FollowThrough: Duration = FollowThroughSeconds; break;
		default: break;
		}
		const double Take = FMath::Min(Remaining, Duration - PhaseTime);
		PhaseTime += Take;
		Remaining -= Take;
		const double Alpha = Duration > 0.0 ? FMath::Clamp(PhaseTime / Duration, 0.0, 1.0) : 1.0;
		const bool bDone = PhaseTime >= Duration - 1e-12;

		switch (Phase)
		{
		case EPhase::DrawBack: StrokeOffset = Pullback * Smooth(Alpha); break;
		case EPhase::Pause: StrokeOffset = Pullback; break;
		case EPhase::Forward: StrokeOffset = Pullback * (1.0 - Alpha * Alpha); break;
		case EPhase::FollowThrough: StrokeOffset = FollowThroughOffset * Smooth(Alpha); break;
		default: break;
		}

		if (!bDone)
		{
			break;
		}
		PhaseTime = 0.0;
		switch (Phase)
		{
		case EPhase::DrawBack: Phase = EPhase::Pause; break;
		case EPhase::Pause: Phase = EPhase::Forward; break;
		case EPhase::Forward:
			StrokeOffset = 0.0;
			Phase = EPhase::FollowThrough;
			UpdatePose();
			FinishContact();
			break;
		case EPhase::FollowThrough: Phase = EPhase::Holding; break;
		default: break;
		}
	}
	UpdatePose();
}

void APtCueActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	StepStrike(DeltaSeconds);
}
