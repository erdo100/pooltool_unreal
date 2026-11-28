// Owner: C4 (cue and cue collision).

#include "Cue/PtCueSubsystem.h"

#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Cue/PtCueActor.h"
#include "Engine/World.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

APtCueActor* UPtCueSubsystem::GetCue()
{
	if (Cue == nullptr && GetWorld() != nullptr)
	{
		FActorSpawnParameters Parameters;
		Parameters.Name = TEXT("PtCue");
		Parameters.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
		Cue = GetWorld()->SpawnActor<APtCueActor>(Parameters);
		if (Cue != nullptr)
		{
			Cue->SetActorHiddenInGame(true);
#if WITH_EDITOR
			Cue->SetActorLabel(TEXT("PtCue"));
#endif
		}
	}
	return Cue;
}

PtCue::FCueSpecs UPtCueSubsystem::GetCueSpecs() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>())
		{
			const TOptional<FPtTableGeometry>& Geometry = Tables->GetGeometry();
			if (Geometry.IsSet())
			{
				return PtCue::SpecsForTableType(Geometry->TableType);
			}
		}
	}
	return PtCue::PoolSpecs();
}

void UPtCueSubsystem::SetStroke(const FPtStroke& Stroke, const FVector& CueBallLocation, double BallRadiusCm)
{
	LastBallRadiusCm = BallRadiusCm > 0.0 ? BallRadiusCm : LastBallRadiusCm;
	if (APtCueActor* Actor = GetCue())
	{
		Actor->ApplyStroke(Stroke, CueBallLocation, LastBallRadiusCm, GetCueSpecs());
		Actor->SetActorHiddenInGame(false);
	}
}

void UPtCueSubsystem::SetCueVisible(bool bVisible)
{
	if (APtCueActor* Actor = GetCue())
	{
		Actor->SetActorHiddenInGame(!bVisible);
	}
}

void UPtCueSubsystem::SetDrawBack(double Centimetres)
{
	if (Cue != nullptr)
	{
		Cue->SetDrawBack(Centimetres / PoolToolCore::CentimetresPerMetre);
	}
}

void UPtCueSubsystem::PlayStrike(const FPtStroke& Stroke, TFunction<void()> OnContact)
{
	APtCueActor* Actor = GetCue();
	if (Actor == nullptr)
	{
		if (OnContact)
		{
			OnContact();
		}
		return;
	}
	Actor->BeginStrike(Stroke, MoveTemp(OnContact));
}

void UPtCueSubsystem::SetCueCollisionEnabled(bool bEnabled)
{
	bCueCollision = bEnabled;
}

bool UPtCueSubsystem::IsCueCollisionEnabled() const
{
	return bCueCollision;
}

PtCue::FAvoidQuery UPtCueSubsystem::BuildAvoidQuery(const FPtStroke& Stroke, const FVector& CueBallLocation) const
{
	PtCue::FAvoidQuery Query;
	Query.BallCentre = PtUnits::ToPooltoolPosition(CueBallLocation);
	Query.PhiDegrees = Stroke.PhiDegrees;
	Query.ThetaDegrees = FMath::Clamp(Stroke.ThetaDegrees, 0.0, 90.0);
	Query.A = Stroke.A;
	Query.B = Stroke.B;
	Query.Specs = GetCueSpecs();
	double RadiusCm = LastBallRadiusCm;

	const UWorld* World = GetWorld();
	const UPtTableSubsystem* Tables = World != nullptr ? World->GetSubsystem<UPtTableSubsystem>() : nullptr;
	if (Tables != nullptr)
	{
		const TOptional<FPtTableGeometry>& Geometry = Tables->GetGeometry();
		if (Geometry.IsSet())
		{
			Query.Cushions = PtCue::CushionPlanes(Geometry.GetValue());
		}
		if (!Stroke.CueBall.IsEmpty())
		{
			if (const APtBallActor* CueBall = Tables->FindBall(Stroke.CueBall))
			{
				RadiusCm = CueBall->GetRadiusCm();
			}
		}
		const TArray<APtBallActor*> TableBalls = Tables->GetBalls();
		if (Stroke.CueBall.IsEmpty())
		{
			// The state's cue ball: the ball under the cue.
			for (const APtBallActor* Ball : TableBalls)
			{
				if (Ball != nullptr && FVector::DistSquaredXY(Ball->GetActorLocation(), CueBallLocation) < 0.25)
				{
					RadiusCm = Ball->GetRadiusCm();
					break;
				}
			}
		}
		for (const APtBallActor* Ball : TableBalls)
		{
			if (Ball == nullptr || Ball->IsHidden())
			{
				continue;
			}
			const bool bIsCueBall = !Stroke.CueBall.IsEmpty()
				? Ball->GetBallId() == Stroke.CueBall
				: FVector::DistSquaredXY(Ball->GetActorLocation(), CueBallLocation) < 0.25;
			if (bIsCueBall)
			{
				continue;
			}
			PtCue::FBlockingBall Other;
			Other.Centre = PtUnits::ToPooltoolPosition(Ball->GetActorLocation());
			Other.Radius = Ball->GetRadiusCm() / PoolToolCore::CentimetresPerMetre;
			Query.Others.Add(Other);
		}
	}
	Query.BallRadius = RadiusCm / PoolToolCore::CentimetresPerMetre;
	return Query;
}

void UPtCueSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (Cue != nullptr)
	{
		Cue->StepStrike(DeltaTime);
	}
}

bool UPtCueSubsystem::IsTickable() const
{
	return Super::IsTickable() && Cue != nullptr && Cue->IsStriking();
}

double UPtCueSubsystem::GetMinimumElevation(const FPtStroke& Stroke, const FVector& CueBallLocation) const
{
	if (!bCueCollision)
	{
		return 0.0;
	}
	return PtCue::MinimumElevation(BuildAvoidQuery(Stroke, CueBallLocation));
}
