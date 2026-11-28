// Owner: C11 (ball in hand). See PtBallInHandSubsystem.h.

#include "BallInHand/PtBallInHandSubsystem.h"

#include "BallInHand/PtBallInHandMarker.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/World.h"
#include "Input/PtInputSubsystem.h"
#include "Link/PtLinkSubsystem.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableSubsystem.h"

void UPtBallInHandSubsystem::Begin(const FPtState& InState)
{
	if (bActive)
	{
		Stop(); // a new turn replaces the running one
	}
	++Serial;
	State = InState;
	BallId.Reset();
	Highlighted.Reset();
	Spot = FPtBallInHandSpot();

	if (State.bGameOver || FPtBallInHandArea::ParseKind(State.BallInHand) == EPtBallInHandKind::None)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[BallInHand] no ball in hand in this state (ball_in_hand '%s'%s)"), *State.BallInHand,
			State.bGameOver ? TEXT(", game over") : TEXT(""));
		return;
	}
	const TOptional<FPtTableGeometry> Geometry = ResolveGeometry(State);
	if (!Geometry.IsSet())
	{
		UE_LOG(LogPoolTool, Error, TEXT("[BallInHand] no table geometry for %s: spawn the table first (C3) or pass a state with table"),
			*State.TableName);
		return;
	}
	Area = FPtBallInHandArea::Make(State.BallInHand, Geometry.GetValue());
	if (!Area.IsValid())
	{
		UE_LOG(LogPoolTool, Error, TEXT("[BallInHand] the table of %s has no playing surface"), *State.TableName);
		return;
	}

	// One movable ball (the usual case, also when it is off the table: the server says
	// whether it may come back) is placed at once; several are picked first.
	FString Single;
	if (State.Movable.IsSet() && State.Movable->Num() == 1)
	{
		Single = State.Movable.GetValue()[0];
	}
	const TArray<FString> Pickable = PtBallInHand::PickableBalls(State);
	if (Single.IsEmpty() && Pickable.Num() == 1)
	{
		Single = Pickable[0];
	}
	if (Single.IsEmpty() && Pickable.Num() == 0)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[BallInHand] no ball may be moved"));
		return;
	}

	bActive = true;
	BindInput();
	if (APtBallInHandMarker* Shown = EnsureMarker())
	{
		Shown->HideAll();
		Shown->ShowArea(Area);
	}
	if (!Single.IsEmpty())
	{
		StartPlacing(Single);
	}
	else
	{
		Stage = EPtBallInHandStage::Pick;
		Spot = FPtBallInHandSpot::Blocked(EPtBallInHandProblem::NoBall, TEXT("pick the ball to move"));
		Highlighted = Pickable.Contains(State.CueBall) ? State.CueBall : Pickable[0];
		if (Marker != nullptr)
		{
			Marker->ShowPick(BallLocation(Highlighted), PtBallInHand::BallRadius(State, Highlighted) * PoolToolCore::CentimetresPerMetre);
		}
		OnSpotChanged.Broadcast(Spot);
	}
	UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] begin: %s, %s"), *State.BallInHand,
		Stage == EPtBallInHandStage::Pick ? TEXT("pick a ball") : *FString::Printf(TEXT("ball '%s'"), *BallId));
}

void UPtBallInHandSubsystem::End()
{
	if (!bActive)
	{
		return;
	}
	Stop();
	UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] ended without placing"));
}

bool UPtBallInHandSubsystem::IsActive() const
{
	return bActive;
}

void UPtBallInHandSubsystem::MoveTo(const FVector& WorldPoint)
{
	if (!bActive || Stage == EPtBallInHandStage::Waiting)
	{
		return;
	}
	const FPtVec2 Pointer = PtUnits::ToPooltoolTablePoint(WorldPoint);
	if (Stage == EPtBallInHandStage::Pick)
	{
		UpdatePick(Pointer);
		return;
	}
	Candidate = Area.Clamp(Pointer, RadiusM);
	ApplyCandidate();
}

void UPtBallInHandSubsystem::Confirm()
{
	if (!bActive)
	{
		return;
	}
	if (Stage == EPtBallInHandStage::Pick)
	{
		if (!Highlighted.IsEmpty())
		{
			StartPlacing(Highlighted);
		}
		return;
	}
	if (Stage != EPtBallInHandStage::Place)
	{
		return; // waiting for the answer
	}

	const FPtBall* Ball = PtBallInHand::FindBall(State, BallId);
	if (!Spot.bFree)
	{
		// The server would refuse it the same way: say why, send nothing.
		FPtPlaceCueBallAck Refused;
		Refused.bOk = false;
		Refused.Reason = Spot.Reason;
		if (Ball != nullptr)
		{
			Refused.Pos = Ball->Pos;
		}
		UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] not placed, %s"), *Spot.Reason);
		OnPlaced.Broadcast(Refused);
		return;
	}
	IPtLink* Link = ResolveLink();
	if (Link == nullptr)
	{
		FPtPlaceCueBallAck Refused;
		Refused.Reason = TEXT("no link to the server");
		UE_LOG(LogPoolTool, Error, TEXT("[BallInHand] %s"), *Refused.Reason);
		SetSpot(FPtBallInHandSpot::Blocked(EPtBallInHandProblem::Refused, Refused.Reason));
		ShowSpot();
		OnPlaced.Broadcast(Refused);
		return;
	}

	FPtPlaceCueBall Request;
	Request.Ball = BallId;
	Request.Pos = Candidate;
	Stage = EPtBallInHandStage::Waiting;
	const int32 RequestSerial = Serial;
	const TWeakObjectPtr<UPtBallInHandSubsystem> WeakThis(this);
	UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] place_cue_ball '%s' at (%.4f, %.4f)"), *BallId, Candidate.X, Candidate.Y);
	Link->PlaceCueBall(Request, [WeakThis, RequestSerial](const TPtReply<FPtPlaceCueBallAck>& Reply)
	{
		if (UPtBallInHandSubsystem* This = WeakThis.Get())
		{
			This->HandleReply(RequestSerial, Reply);
		}
	});
}

void UPtBallInHandSubsystem::SetLink(TSharedPtr<IPtLink> InLink)
{
	LinkOverride = InLink;
}

void UPtBallInHandSubsystem::Deinitialize()
{
	// The world is being torn down: no ball to put back, nothing to report.
	UnbindInput();
	bActive = false;
	Stage = EPtBallInHandStage::Inactive;
	// The world is going away and takes its actors with it; destroying the marker here
	// would only warn ("World has no context").
	Marker = nullptr;
	LinkOverride.Reset();
	Super::Deinitialize();
}

IPtLink* UPtBallInHandSubsystem::ResolveLink() const
{
	if (LinkOverride.IsValid())
	{
		return LinkOverride.Get();
	}
	const UPtLinkSubsystem* Links = UPtLinkSubsystem::Get(this);
	return Links != nullptr ? &Links->GetLink() : nullptr;
}

TOptional<FPtTableGeometry> UPtBallInHandSubsystem::ResolveGeometry(const FPtState& InState) const
{
	// The answer to new_game carries the table; later states do not, and then the table C3
	// spawned for this game, or the welcome's list of tables, has it.
	if (InState.Table.IsSet())
	{
		return InState.Table;
	}
	if (const UPtTableSubsystem* Tables = GetWorld()->GetSubsystem<UPtTableSubsystem>())
	{
		if (Tables->GetGeometry().IsSet())
		{
			return Tables->GetGeometry();
		}
	}
	if (const IPtLink* Link = ResolveLink())
	{
		const TOptional<FPtWelcome>& Welcome = Link->GetWelcome();
		if (Welcome.IsSet() && Welcome->TableGeometries.IsSet())
		{
			if (const FPtTableGeometry* Found = Welcome->TableGeometries->Find(InState.TableName))
			{
				return *Found;
			}
		}
	}
	return {};
}

void UPtBallInHandSubsystem::StartPlacing(const FString& Id)
{
	BallId = Id;
	Highlighted.Reset();
	RadiusM = PtBallInHand::BallRadius(State, Id);
	const FPtBall* Ball = PtBallInHand::FindBall(State, Id);
	const bool bOnTable = Ball != nullptr && Ball->bOnTable;

	// Where it lies, if that is a free spot of the area; otherwise the free spot nearest to
	// it (or to the area's middle when the ball is off the table).
	const FPtVec2 Preferred = bOnTable ? FPtVec2{Ball->Pos.X, Ball->Pos.Y} : Area.DefaultPoint(RadiusM);
	const TOptional<FPtVec2> Free = PtBallInHand::FindFreeSpot(State, Area, BallId, Preferred);
	Candidate = Free.IsSet() ? Free.GetValue() : Area.Clamp(Preferred, RadiusM);
	Stage = EPtBallInHandStage::Place;

	if (Marker != nullptr)
	{
		Marker->ShowPick({}, 0.0);
		Marker->ShowOrigin(bOnTable ? BallLocation(Id) : TOptional<FVector>(), RadiusM * PoolToolCore::CentimetresPerMetre);
	}
	ApplyCandidate();
}

void UPtBallInHandSubsystem::UpdatePick(const FPtVec2& Pointer)
{
	// As pooltool: the movable ball nearest to the pointer, however far.
	double Best = TNumericLimits<double>::Max();
	FString Nearest;
	for (const FString& Id : PtBallInHand::PickableBalls(State))
	{
		const FPtBall* Ball = PtBallInHand::FindBall(State, Id);
		const double Distance = FMath::Square(Ball->Pos.X - Pointer.X) + FMath::Square(Ball->Pos.Y - Pointer.Y);
		if (Distance < Best)
		{
			Best = Distance;
			Nearest = Id;
		}
	}
	if (Nearest.IsEmpty() || Nearest == Highlighted)
	{
		return;
	}
	Highlighted = Nearest;
	if (Marker != nullptr)
	{
		Marker->ShowPick(BallLocation(Highlighted), PtBallInHand::BallRadius(State, Highlighted) * PoolToolCore::CentimetresPerMetre);
	}
}

void UPtBallInHandSubsystem::ApplyCandidate()
{
	MoveBallActor(BallId, PoolToolCore::PtVector{Candidate.X, Candidate.Y, RadiusM}, true);
	SetSpot(PtBallInHand::CheckSpot(State, Area, BallId, Candidate));
	ShowSpot();
}

void UPtBallInHandSubsystem::SetSpot(const FPtBallInHandSpot& NewSpot)
{
	if (NewSpot == Spot)
	{
		return;
	}
	Spot = NewSpot;
	OnSpotChanged.Broadcast(Spot);
}

void UPtBallInHandSubsystem::ShowSpot()
{
	if (Marker == nullptr || BallId.IsEmpty())
	{
		return;
	}
	const double RadiusCm = RadiusM * PoolToolCore::CentimetresPerMetre;
	Marker->ShowSpot(PtUnits::ToUnrealLocation(PoolToolCore::PtVector{Candidate.X, Candidate.Y, RadiusM}), RadiusCm, Spot.bFree);
	const FPtBall* Other = Spot.Problem == EPtBallInHandProblem::Overlap ? PtBallInHand::FindBall(State, Spot.OtherBall) : nullptr;
	Marker->ShowBlocker(Other != nullptr ? BallLocation(Other->Id) : TOptional<FVector>(),
		Other != nullptr ? PtBallInHand::BallRadius(State, Other->Id) * PoolToolCore::CentimetresPerMetre : 0.0);
}

void UPtBallInHandSubsystem::MoveBallActor(const FString& Id, const PoolToolCore::PtVector& Position, bool bVisible) const
{
	const UPtTableSubsystem* Tables = GetWorld()->GetSubsystem<UPtTableSubsystem>();
	APtBallActor* Actor = Tables != nullptr && !Id.IsEmpty() ? Tables->FindBall(Id, 0) : nullptr;
	if (Actor == nullptr)
	{
		return; // no ball actor (C3 has not synced the balls): only the marker moves
	}
	Actor->SetActorLocation(PtUnits::ToUnrealLocation(Position), false, nullptr, ETeleportType::TeleportPhysics);
	Actor->SetOnTable(bVisible);
}

void UPtBallInHandSubsystem::RestoreBall()
{
	if (const FPtBall* Ball = PtBallInHand::FindBall(State, BallId))
	{
		MoveBallActor(BallId, Ball->Pos, Ball->bOnTable);
	}
}

void UPtBallInHandSubsystem::Stop()
{
	UnbindInput();
	if (Stage == EPtBallInHandStage::Place || Stage == EPtBallInHandStage::Waiting)
	{
		RestoreBall();
	}
	if (Marker != nullptr)
	{
		Marker->HideAll();
	}
	bActive = false;
	Stage = EPtBallInHandStage::Inactive;
	Highlighted.Reset();
}

void UPtBallInHandSubsystem::BindInput()
{
	UnbindInput();
	if (UPtInputSubsystem* Input = GetWorld()->GetSubsystem<UPtInputSubsystem>())
	{
		PointerHandle = Input->OnPointerMoved.AddUObject(this, &UPtBallInHandSubsystem::HandlePointerMoved);
		ConfirmHandle = Input->OnConfirm.AddUObject(this, &UPtBallInHandSubsystem::HandleConfirm);
	}
}

void UPtBallInHandSubsystem::UnbindInput()
{
	UWorld* World = GetWorld();
	UPtInputSubsystem* Input = World != nullptr ? World->GetSubsystem<UPtInputSubsystem>() : nullptr;
	if (Input != nullptr)
	{
		Input->OnPointerMoved.Remove(PointerHandle);
		Input->OnConfirm.Remove(ConfirmHandle);
	}
	PointerHandle.Reset();
	ConfirmHandle.Reset();
}

void UPtBallInHandSubsystem::HandlePointerMoved(const FVector& WorldPoint)
{
	MoveTo(WorldPoint);
}

void UPtBallInHandSubsystem::HandleConfirm()
{
	Confirm();
}

void UPtBallInHandSubsystem::HandleReply(int32 RequestSerial, const TPtReply<FPtPlaceCueBallAck>& Reply)
{
	if (RequestSerial != Serial)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] dropped the answer to an earlier turn's place_cue_ball"));
		return;
	}
	const bool bWaiting = bActive && Stage == EPtBallInHandStage::Waiting;
	if (!Reply.IsOk() || !Reply.Value->bOk)
	{
		FPtPlaceCueBallAck Refused;
		if (Reply.IsOk())
		{
			// A refused spot is part of the game, not a fault.
			Refused = Reply.Value.GetValue();
			UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] the server refused the spot: %s"), *Refused.Reason);
		}
		else
		{
			Refused.Reason = FString::Printf(TEXT("%s: %s"), *Reply.Error.Code, *Reply.Error.Message);
			UE_LOG(LogPoolTool, Warning, TEXT("[BallInHand] place_cue_ball failed: %s"), *Refused.Reason);
		}
		if (bWaiting)
		{
			Stage = EPtBallInHandStage::Place;
			SetSpot(FPtBallInHandSpot::Blocked(EPtBallInHandProblem::Refused, Refused.Reason));
			ShowSpot();
		}
		OnPlaced.Broadcast(Refused);
		return;
	}

	// Placed: the server's position counts (it sets z).
	const FPtPlaceCueBallAck& Ack = Reply.Value.GetValue();
	const PoolToolCore::PtVector Placed = Ack.Pos.Get(PoolToolCore::PtVector{Candidate.X, Candidate.Y, RadiusM});
	const FString PlacedId = BallId;
	if (FPtBall* Ball = State.Balls.FindByPredicate([&PlacedId](const FPtBall& Entry) { return Entry.Id == PlacedId; }))
	{
		Ball->Pos = Placed;
		Ball->bOnTable = true;
		Ball->Motion = static_cast<int32>(EPtMotion::Stationary);
	}
	MoveBallActor(PlacedId, Placed, true);
	UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] placed '%s' at (%.4f, %.4f)"), *PlacedId, Placed.X, Placed.Y);
	if (bWaiting)
	{
		SetSpot(FPtBallInHandSpot::Free());
		Stop();
	}
	OnPlaced.Broadcast(Ack);
	if (bWaiting)
	{
		OnFinished.Broadcast();
	}
}

APtBallInHandMarker* UPtBallInHandSubsystem::EnsureMarker()
{
	if (Marker == nullptr)
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		Marker = GetWorld()->SpawnActor<APtBallInHandMarker>(APtBallInHandMarker::StaticClass(), FTransform::Identity, Parameters);
		if (Marker == nullptr)
		{
			UE_LOG(LogPoolTool, Warning, TEXT("[BallInHand] could not spawn the marker; placing works without it"));
		}
	}
	return Marker;
}

TOptional<FVector> UPtBallInHandSubsystem::BallLocation(const FString& Id) const
{
	const FPtBall* Ball = PtBallInHand::FindBall(State, Id);
	if (Ball == nullptr || !Ball->bOnTable)
	{
		return {};
	}
	return PtUnits::ToUnrealLocation(Ball->Pos);
}
