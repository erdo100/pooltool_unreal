// Owner: C12 (call shot and pick ball).

#include "CallShot/PtCallShotSubsystem.h"

#include "CallShot/PtCallShotMarker.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"
#include "Input/PtInputSubsystem.h"
#include "Link/PtLinkSubsystem.h"
#include "Table/PtTableSubsystem.h"

namespace PtCallShotDetail
{
	/** A ball is under the pointer within this many ball radii of its centre. */
	constexpr double BallPickFactor = 1.5;
	/** A pocket is under the pointer within this many pocket radii of its centre. */
	constexpr double PocketPickFactor = 2.0;
	/** Rings lie just above the cloth; pocket rings above the rail, so the cushion does not hide them. */
	constexpr double BallRingZ = 0.3;
	constexpr double PocketRingZ = 3.0;

	// Blue, orange and violet (Okabe-Ito), distinguishable without red against green.
	const FColor Candidate(0, 114, 178);
	const FColor Hover(230, 159, 0);
	const FColor Selected(170, 70, 200);
}

void UPtCallShotSubsystem::BeginCallShot(const FPtState& State)
{
	Start(State, EPtCallShotStage::Ball);
}

void UPtCallShotSubsystem::BeginPickBall(const FPtState& State)
{
	Start(State, EPtCallShotStage::PickBall);
}

void UPtCallShotSubsystem::Start(const FPtState& State, EPtCallShotStage NewStage)
{
	End();
	++Serial;

	const bool bPick = NewStage == EPtCallShotStage::PickBall;
	for (const FPtBall& Ball : State.Balls)
	{
		if (!Ball.bOnTable)
		{
			continue;
		}
		const bool bAllowed = bPick ? (!State.Cueable.IsSet() || State.Cueable->Contains(Ball.Id)) : State.LegalTargets.Contains(Ball.Id);
		if (bAllowed)
		{
			FTarget Target;
			Target.Id = Ball.Id;
			Target.Location = PtUnits::ToUnrealLocation(Ball.Pos);
			Target.Location.Z = 0.0;
			Target.RadiusCm = Ball.Radius * PoolToolCore::CentimetresPerMetre;
			Balls.Add(Target);
		}
	}

	if (!bPick)
	{
		// The state carries the table only in the answer to new_game; the table subsystem holds it after.
		const FPtTableGeometry* Geometry = nullptr;
		if (State.Table.IsSet())
		{
			Geometry = &State.Table.GetValue();
		}
		else if (UPtTableSubsystem* Tables = GetWorld() ? GetWorld()->GetSubsystem<UPtTableSubsystem>() : nullptr)
		{
			Geometry = Tables->GetGeometry().IsSet() ? &Tables->GetGeometry().GetValue() : nullptr;
		}
		if (Geometry != nullptr)
		{
			for (const FPtPocket& Pocket : Geometry->Pockets)
			{
				FTarget Target;
				Target.Id = Pocket.Id;
				Target.Location = PtUnits::ToUnrealLocation(Pocket.Center);
				Target.Location.Z = 0.0;
				Target.RadiusCm = Pocket.Radius * PoolToolCore::CentimetresPerMetre;
				Pockets.Add(Target);
			}
		}
		if (Pockets.IsEmpty())
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[CallShot] no pockets known: a pocket cannot be called"));
		}
	}
	if (Balls.IsEmpty())
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[CallShot] no ball can be chosen (%s)"), bPick ? TEXT("cueable") : TEXT("legal_targets"));
	}

	Stage = NewStage;
	LastRejection.Empty();
	Bind();
	UE_LOG(LogPoolTool, Log, TEXT("[CallShot] %s: %d balls, %d pockets"), bPick ? TEXT("pick ball") : TEXT("call shot"), Balls.Num(), Pockets.Num());
	UpdateMarker();
}

void UPtCallShotSubsystem::End()
{
	if (Stage == EPtCallShotStage::Inactive)
	{
		return;
	}
	++Serial;
	Stage = EPtCallShotStage::Inactive;
	Unbind();
	Balls.Reset();
	Pockets.Reset();
	ResetChoice();
	if (Marker != nullptr)
	{
		Marker->Destroy();
		Marker = nullptr;
	}
}

bool UPtCallShotSubsystem::IsActive() const
{
	return Stage != EPtCallShotStage::Inactive;
}

TArray<FString> UPtCallShotSubsystem::GetCandidateBalls() const
{
	TArray<FString> Ids;
	if (Stage == EPtCallShotStage::Ball || Stage == EPtCallShotStage::PickBall)
	{
		for (const FTarget& Target : Balls)
		{
			Ids.Add(Target.Id);
		}
	}
	return Ids;
}

TArray<FString> UPtCallShotSubsystem::GetPockets() const
{
	TArray<FString> Ids;
	for (const FTarget& Target : Pockets)
	{
		Ids.Add(Target.Id);
	}
	return Ids;
}

const UPtCallShotSubsystem::FTarget* UPtCallShotSubsystem::Nearest(const TArray<FTarget>& Targets, const FVector& Point, double ToleranceFactor)
{
	const FTarget* Best = nullptr;
	double BestDistance = TNumericLimits<double>::Max();
	for (const FTarget& Target : Targets)
	{
		const double Distance = FVector2D::Distance(FVector2D(Target.Location), FVector2D(Point));
		if (Distance <= Target.RadiusCm * ToleranceFactor && Distance < BestDistance)
		{
			Best = &Target;
			BestDistance = Distance;
		}
	}
	return Best;
}

void UPtCallShotSubsystem::HoverAt(const FVector& WorldPoint)
{
	FString NewBall;
	FString NewPocket;
	switch (Stage)
	{
	case EPtCallShotStage::Ball:
	case EPtCallShotStage::PickBall:
		if (const FTarget* Target = Nearest(Balls, WorldPoint, PtCallShotDetail::BallPickFactor))
		{
			NewBall = Target->Id;
		}
		break;
	case EPtCallShotStage::Pocket:
		if (const FTarget* Target = Nearest(Pockets, WorldPoint, PtCallShotDetail::PocketPickFactor))
		{
			NewPocket = Target->Id;
		}
		break;
	default:
		return;
	}
	if (NewBall != HoveredBall || NewPocket != HoveredPocket)
	{
		HoveredBall = NewBall;
		HoveredPocket = NewPocket;
		UpdateMarker();
	}
}

void UPtCallShotSubsystem::Confirm()
{
	switch (Stage)
	{
	case EPtCallShotStage::Ball:
		if (!HoveredBall.IsEmpty())
		{
			SelectedBall = HoveredBall;
			HoveredBall.Empty();
			Stage = EPtCallShotStage::Pocket;
			UpdateMarker();
		}
		break;
	case EPtCallShotStage::Pocket:
		if (!HoveredPocket.IsEmpty())
		{
			SendCall();
		}
		break;
	case EPtCallShotStage::PickBall:
		if (!HoveredBall.IsEmpty())
		{
			// Copy first: End() clears the member, and a handler may begin the next phase.
			const FString Picked = HoveredBall;
			End();
			UE_LOG(LogPoolTool, Log, TEXT("[CallShot] picked %s"), *Picked);
			OnPicked.Broadcast(Picked);
		}
		break;
	default:
		break;
	}
}

void UPtCallShotSubsystem::SendCall()
{
	IPtLink* Link = GetLinkPtr();
	if (Link == nullptr)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[CallShot] no link: the call cannot be sent"));
		LastRejection = TEXT("no link");
		OnRejected.Broadcast(LastRejection);
		return;
	}
	FPtCallShot Request;
	Request.Ball = SelectedBall;
	Request.Pocket = HoveredPocket;
	UE_LOG(LogPoolTool, Log, TEXT("[CallShot] call %s in %s"), *Request.Ball, *Request.Pocket);
	Stage = EPtCallShotStage::Waiting;
	UpdateMarker();

	const int32 RequestSerial = Serial;
	TWeakObjectPtr<UPtCallShotSubsystem> WeakThis(this);
	Link->CallShot(Request, [WeakThis, RequestSerial](const TPtReply<FPtCallShotAck>& Reply)
	{
		UPtCallShotSubsystem* Self = WeakThis.Get();
		if (Self == nullptr)
		{
			return;
		}
		if (!Reply.IsOk())
		{
			Self->OnCallReply(RequestSerial, false, Reply.Error.Message.IsEmpty() ? Reply.Error.Code : Reply.Error.Message);
		}
		else
		{
			Self->OnCallReply(RequestSerial, Reply.Value->bOk, Reply.Value->Reason);
		}
	});
}

void UPtCallShotSubsystem::OnCallReply(int32 RequestSerial, bool bOk, const FString& Reason)
{
	if (RequestSerial != Serial || Stage != EPtCallShotStage::Waiting)
	{
		return; // ended or restarted meanwhile
	}
	if (bOk)
	{
		const FString Ball = SelectedBall;
		const FString Pocket = HoveredPocket;
		End();
		OnCalled.Broadcast(Ball, Pocket);
		return;
	}
	UE_LOG(LogPoolTool, Log, TEXT("[CallShot] call refused: %s"), *Reason);
	LastRejection = Reason.IsEmpty() ? FString(TEXT("refused")) : Reason;
	ResetChoice();
	Stage = EPtCallShotStage::Ball;
	UpdateMarker();
	OnRejected.Broadcast(LastRejection);
}

void UPtCallShotSubsystem::OnPointerMoved(const FVector& WorldPoint)
{
	HoverAt(WorldPoint);
}

void UPtCallShotSubsystem::OnCancelRequested()
{
	// Esc leaves the pocket choice for the ball choice; leaving the phase is C9's business,
	// so at the ball choice Esc is handed on as OnBackOut (C9 pauses on it).
	if (Stage == EPtCallShotStage::Pocket)
	{
		ResetChoice();
		Stage = EPtCallShotStage::Ball;
		UpdateMarker();
	}
	else if (Stage == EPtCallShotStage::Ball)
	{
		OnBackOut.Broadcast();
	}
}

void UPtCallShotSubsystem::ResetChoice()
{
	HoveredBall.Empty();
	HoveredPocket.Empty();
	SelectedBall.Empty();
}

void UPtCallShotSubsystem::Bind()
{
	Unbind();
	if (UWorld* World = GetWorld())
	{
		if (UPtInputSubsystem* Input = World->GetSubsystem<UPtInputSubsystem>())
		{
			PointerHandle = Input->OnPointerMoved.AddUObject(this, &UPtCallShotSubsystem::OnPointerMoved);
			ConfirmHandle = Input->OnConfirm.AddUObject(this, &UPtCallShotSubsystem::Confirm);
			CancelHandle = Input->OnCancel.AddUObject(this, &UPtCallShotSubsystem::OnCancelRequested);
		}
	}
}

void UPtCallShotSubsystem::Unbind()
{
	UWorld* World = GetWorld();
	UPtInputSubsystem* Input = World ? World->GetSubsystem<UPtInputSubsystem>() : nullptr;
	if (Input != nullptr)
	{
		Input->OnPointerMoved.Remove(PointerHandle);
		Input->OnConfirm.Remove(ConfirmHandle);
		Input->OnCancel.Remove(CancelHandle);
	}
	PointerHandle.Reset();
	ConfirmHandle.Reset();
	CancelHandle.Reset();
}

void UPtCallShotSubsystem::UpdateMarker()
{
	using namespace PtCallShotDetail;
	UWorld* World = GetWorld();
	if (Stage == EPtCallShotStage::Inactive || World == nullptr)
	{
		return;
	}
	if (Marker == nullptr)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Marker = World->SpawnActor<APtCallShotMarker>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (Marker == nullptr)
		{
			return;
		}
	}

	TArray<FPtMarkerRing> Rings;
	auto AddRing = [&Rings](const FVector& Center, double Z, double Inner, double Outer, const FColor& Color)
	{
		FPtMarkerRing Ring;
		Ring.Center = FVector(Center.X, Center.Y, Z);
		Ring.InnerRadius = static_cast<float>(Inner);
		Ring.OuterRadius = static_cast<float>(Outer);
		Ring.Color = Color;
		Rings.Add(Ring);
	};
	auto AddBall = [&](const FTarget& Ball)
	{
		const double R = Ball.RadiusCm;
		if (Ball.Id == SelectedBall && Stage != EPtCallShotStage::Ball)
		{
			AddRing(Ball.Location, BallRingZ, R * 1.15, R * 1.35, Selected);
			AddRing(Ball.Location, BallRingZ, R * 1.5, R * 1.7, Selected);
		}
		else if (Ball.Id == HoveredBall)
		{
			AddRing(Ball.Location, BallRingZ, R * 1.15, R * 1.65, Hover);
		}
		else
		{
			AddRing(Ball.Location, BallRingZ, R * 1.15, R * 1.3, Candidate);
		}
	};

	if (Stage == EPtCallShotStage::Ball || Stage == EPtCallShotStage::PickBall)
	{
		for (const FTarget& Ball : Balls)
		{
			AddBall(Ball);
		}
	}
	else
	{
		for (const FTarget& Ball : Balls)
		{
			if (Ball.Id == SelectedBall)
			{
				AddBall(Ball);
			}
		}
		for (const FTarget& Pocket : Pockets)
		{
			const double R = Pocket.RadiusCm;
			if (Pocket.Id == HoveredPocket)
			{
				AddRing(Pocket.Location, PocketRingZ, R * 0.9, R * 1.35, Hover);
			}
			else if (Stage == EPtCallShotStage::Pocket)
			{
				AddRing(Pocket.Location, PocketRingZ, R * 0.95, R * 1.1, Candidate);
			}
		}
	}
	Marker->SetRings(Rings);
}

IPtLink* UPtCallShotSubsystem::GetLinkPtr() const
{
	if (LinkOverride.IsValid())
	{
		return LinkOverride.Get();
	}
	if (UPtLinkSubsystem* Links = UPtLinkSubsystem::Get(this))
	{
		return &Links->GetLink();
	}
	return nullptr;
}

void UPtCallShotSubsystem::Deinitialize()
{
	End();
	Super::Deinitialize();
}
