// Owner: C11 (ball in hand). See PtBallInHandDemo.h.

#include "BallInHand/PtBallInHandDemo.h"

#include "BallInHand/PtBallInHandSubsystem.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/PtLog.h"
#include "Core/PtUnits.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMathLibrary.h"
#include "Link/PtLinkSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Mock/PtMockLink.h"
#include "Table/PtBallActor.h"
#include "Table/PtTableActor.h"
#include "Table/PtTableSubsystem.h"

namespace PtBallInHandDemoDetail
{
	const TCHAR* const Area = TEXT("BallInHand");

	bool IsThisDemo()
	{
		FString Demo;
		return FParse::Value(FCommandLine::Get(), TEXT("-PtDemo="), Demo) && Demo == Area;
	}

	FString Option(const TCHAR* Key, const FString& Default)
	{
		FString Value;
		return FParse::Value(FCommandLine::Get(), Key, Value) && !Value.IsEmpty() ? Value : Default;
	}

	/** A plain lit colour on an engine shape (stand-ins only). */
	UMaterialInterface* Paint(UObject* Outer, const FLinearColor& Color)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (Base == nullptr)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, Outer);
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		return Material;
	}

	FLinearColor BallColor(const FString& Id)
	{
		if (Id == TEXT("cue") || Id == TEXT("white"))
		{
			return FLinearColor(0.85f, 0.85f, 0.8f);
		}
		if (Id == TEXT("1") || Id == TEXT("yellow"))
		{
			return FLinearColor(0.9f, 0.65f, 0.05f);
		}
		if (Id == TEXT("black"))
		{
			return FLinearColor(0.02f, 0.02f, 0.02f);
		}
		if (Id == TEXT("pink"))
		{
			return FLinearColor(0.9f, 0.45f, 0.55f);
		}
		if (Id.StartsWith(TEXT("red")))
		{
			return FLinearColor(0.6f, 0.03f, 0.03f);
		}
		return FLinearColor(0.5f, 0.5f, 0.55f);
	}
}

bool UPtBallInHandDemoSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Super::ShouldCreateSubsystem(Outer) && PtBallInHandDemoDetail::IsThisDemo();
}

void UPtBallInHandDemoSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld() || !PtBallInHandDemoDetail::IsThisDemo())
	{
		return;
	}
	const UPtLinkSubsystem* Links = UPtLinkSubsystem::Get(&InWorld);
	if (Links == nullptr || !Links->IsMock())
	{
		UE_LOG(LogPoolTool, Error, TEXT("[BallInHand] demo: needs -PtMock (the mock link sets ball in hand)"));
		return;
	}
	WeakLink = Links->GetLinkRef();
	GameType = PtBallInHandDemoDetail::Option(TEXT("-PtBallInHandGame="), TEXT("NINEBALL"));
	const FString UsualArea = GameType == TEXT("SNOOKER") ? PtProtocol::BallInHand::Semicircle
		: (GameType == TEXT("NINEBALL") || GameType == TEXT("EIGHTBALL")) ? PtProtocol::BallInHand::BehindLine
		: PtProtocol::BallInHand::Anywhere;
	Area = PtBallInHandDemoDetail::Option(TEXT("-PtBallInHandArea="), UsualArea);
	SpotKind = PtBallInHandDemoDetail::Option(TEXT("-PtBallInHandSpot="), TEXT("free"));
	UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] demo: %s, %s, %s spot"), *GameType, *Area, *SpotKind);

	IPtLink* Link = GetLink();
	if (Link->GetStatus() == EPtLinkStatus::Connected)
	{
		StartGame();
	}
	else
	{
		StatusHandle = Link->OnStatusChanged.AddUObject(this, &UPtBallInHandDemoSubsystem::HandleStatus);
	}
}

void UPtBallInHandDemoSubsystem::Deinitialize()
{
	if (IPtLink* Link = GetLink())
	{
		Link->OnStatusChanged.Remove(StatusHandle);
		Link->OnState.Remove(StateHandle);
	}
	StandIns.Reset();
	Super::Deinitialize();
}

IPtLink* UPtBallInHandDemoSubsystem::GetLink() const
{
	// UPtLinkSubsystem keeps the link alive while the game runs.
	return WeakLink.Pin().Get();
}

void UPtBallInHandDemoSubsystem::HandleStatus(EPtLinkStatus Status)
{
	if (Status == EPtLinkStatus::Connected)
	{
		StartGame();
	}
}

void UPtBallInHandDemoSubsystem::StartGame()
{
	if (bStarted)
	{
		return;
	}
	bStarted = true;
	FPtNewGame Request;
	Request.GameType = GameType;
	const TWeakObjectPtr<UPtBallInHandDemoSubsystem> WeakThis(this);
	GetLink()->NewGame(Request, [WeakThis](const TPtReply<FPtState>& Reply)
	{
		if (UPtBallInHandDemoSubsystem* This = WeakThis.Get())
		{
			This->HandleNewGame(Reply);
		}
	});
}

void UPtBallInHandDemoSubsystem::HandleNewGame(const TPtReply<FPtState>& Reply)
{
	if (!Reply.IsOk() || !Reply.Value->Table.IsSet())
	{
		UE_LOG(LogPoolTool, Error, TEXT("[BallInHand] demo: new_game failed: %s %s"), *Reply.Error.Code, *Reply.Error.Message);
		return;
	}
	const FPtState& State = Reply.Value.GetValue();
	UPtTableSubsystem* Tables = GetWorld()->GetSubsystem<UPtTableSubsystem>();
	Tables->SpawnTable(State.TableName, State.Table.GetValue());
	Tables->SyncBalls(State.Balls);
	AddStandIns(State, State.Table.GetValue());

	// The mock reports ball in hand with its next state event.
	IPtLink* Link = GetLink();
	StateHandle = Link->OnState.AddUObject(this, &UPtBallInHandDemoSubsystem::HandleState);
	static_cast<FPtMockLink*>(Link)->SetBallInHand(Area);
}

void UPtBallInHandDemoSubsystem::HandleState(const FPtState& State)
{
	if (bReady || State.BallInHand != Area)
	{
		return;
	}
	bReady = true;
	GetLink()->OnState.Remove(StateHandle);

	UPtBallInHandSubsystem* Hand = GetWorld()->GetSubsystem<UPtBallInHandSubsystem>();
	FPtState Placing = State;
	if (SpotKind == TEXT("pick"))
	{
		Placing.Movable.Reset(); // every ball may be moved: the pointer picks one first
	}
	Hand->Begin(Placing);
	if (!Hand->IsActive())
	{
		UE_LOG(LogPoolTool, Error, TEXT("[BallInHand] demo: the turn did not start"));
		return;
	}
	const FPtBallInHandArea& Shape = Hand->GetArea();
	const double R = PtBallInHand::BallRadius(State, Hand->GetBallId().IsEmpty() ? State.CueBall : Hand->GetBallId());

	// The first other ball inside the area: blocked means half on top of it.
	const FPtBall* Other = State.Balls.FindByPredicate([&State, &Shape, R](const FPtBall& Ball)
	{
		return Ball.Id != State.CueBall && Ball.bOnTable && Shape.Contains(FPtVec2{Ball.Pos.X, Ball.Pos.Y}, R);
	});
	FPtVec2 Pointer;
	if (SpotKind == TEXT("blocked") && Other != nullptr)
	{
		Pointer = FPtVec2{Other->Pos.X + 1.1 * R, Other->Pos.Y + 0.6 * R};
	}
	else if (SpotKind == TEXT("pick") && Other != nullptr)
	{
		Pointer = FPtVec2{Other->Pos.X + 0.5 * R, Other->Pos.Y};
	}
	else
	{
		// Well inside the area, clear of the cushions.
		switch (Shape.Kind)
		{
		case EPtBallInHandKind::BehindLine:
			Pointer = FPtVec2{Shape.W * 0.55, Shape.LineY * 0.55};
			break;
		case EPtBallInHandKind::Semicircle:
			Pointer = FPtVec2{Shape.Center.X - Shape.Radius * 0.45, Shape.Center.Y - Shape.Radius * 0.4};
			break;
		default:
			Pointer = FPtVec2{Shape.W * 0.55, Shape.L * 0.3};
			break;
		}
	}
	Hand->MoveTo(PtUnits::ToUnrealLocation(Pointer, 0.0));
	// The middle of the area, so its outline and the ball are both in the picture.
	FPtVec2 Focus = Hand->GetStage() == EPtBallInHandStage::Pick ? Pointer : Hand->GetPosition();
	if (Shape.Kind == EPtBallInHandKind::BehindLine)
	{
		Focus = FPtVec2{Shape.W / 2.0, Shape.LineY * 0.5};
	}
	else if (Shape.Kind == EPtBallInHandKind::Semicircle)
	{
		Focus = FPtVec2{Shape.Center.X, Shape.Center.Y - Shape.Radius * 0.4};
	}
	ViewFrom(PtUnits::ToUnrealLocation(Focus, 0.0));
	if (Hand->GetStage() == EPtBallInHandStage::Pick)
	{
		UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] demo: picking, the pointer is on the '%s' ball"), *Hand->GetHighlightedBall());
	}
	else
	{
		UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] demo: ball '%s' at (%.3f, %.3f), %s"), *Hand->GetBallId(), Hand->GetPosition().X,
			Hand->GetPosition().Y, Hand->GetSpot().bFree ? TEXT("free") : *Hand->GetSpot().Reason);
	}
	UE_LOG(LogPoolTool, Log, TEXT("[BallInHand] demo ready"));
}

void UPtBallInHandDemoSubsystem::AddStandIns(const FPtState& State, const FPtTableGeometry& Table)
{
	using namespace PtBallInHandDemoDetail;
	UWorld* World = GetWorld();
	UPtTableSubsystem* Tables = World->GetSubsystem<UPtTableSubsystem>();
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	const APtTableActor* TableActor = Tables->GetTable();
	if (Plane != nullptr && Cube != nullptr && (TableActor == nullptr || TableActor->FindComponentByClass<UPrimitiveComponent>() == nullptr))
	{
		const bool bCarom = Table.IsProcedural();
		// Dark: the level's placeholder light is bright (D2 sets the real one).
		const FLinearColor Cloth = bCarom ? FLinearColor(0.01f, 0.04f, 0.14f) : FLinearColor(0.01f, 0.07f, 0.025f);
		const double Length = Table.L * PoolToolCore::CentimetresPerMetre; // along Unreal X
		const double Width = Table.W * PoolToolCore::CentimetresPerMetre;  // along Unreal Y
		auto Spawn = [this, World](UStaticMesh* Mesh, const FVector& Location, const FVector& Scale, const FLinearColor& Color)
		{
			AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Location, FRotator::ZeroRotator);
			if (Actor == nullptr)
			{
				return;
			}
			UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetStaticMesh(Mesh);
			Component->SetMaterial(0, Paint(Actor, Color));
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Actor->SetActorScale3D(Scale);
			StandIns.Add(Actor);
		};
		// The plane is 100 cm square around its pivot; the cube 100 cm around its centre.
		Spawn(Plane, FVector(Length / 2.0, Width / 2.0, 0.0), FVector(Length / 100.0, Width / 100.0, 1.0), Cloth);
		const double Rail = 10.0;
		const double Height = 4.0;
		const FLinearColor Wood(0.12f, 0.05f, 0.02f);
		Spawn(Cube, FVector(-Rail / 2.0, Width / 2.0, Height / 2.0), FVector(Rail / 100.0, (Width + 2.0 * Rail) / 100.0, Height / 100.0), Wood);
		Spawn(Cube, FVector(Length + Rail / 2.0, Width / 2.0, Height / 2.0), FVector(Rail / 100.0, (Width + 2.0 * Rail) / 100.0, Height / 100.0), Wood);
		Spawn(Cube, FVector(Length / 2.0, -Rail / 2.0, Height / 2.0), FVector(Length / 100.0, Rail / 100.0, Height / 100.0), Wood);
		Spawn(Cube, FVector(Length / 2.0, Width + Rail / 2.0, Height / 2.0), FVector(Length / 100.0, Rail / 100.0, Height / 100.0), Wood);
	}
	if (Sphere == nullptr)
	{
		return;
	}
	for (APtBallActor* Ball : Tables->GetBalls(0))
	{
		if (Ball == nullptr || Ball->FindComponentByClass<UPrimitiveComponent>() != nullptr)
		{
			continue;
		}
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Ball, TEXT("DemoSphere"));
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetStaticMesh(Sphere);
		Component->SetMaterial(0, Paint(Component, BallColor(Ball->GetBallId())));
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetupAttachment(Ball->GetRootComponent());
		Component->SetRelativeScale3D(FVector(2.0 * Ball->GetRadiusCm() / 100.0));
		Component->RegisterComponent();
	}
}

void UPtBallInHandDemoSubsystem::ViewFrom(const FVector& Focus)
{
	UWorld* World = GetWorld();
	APlayerController* Controller = World->GetFirstPlayerController();
	// From behind the head rail (Unreal -X), looking down at the spot.
	const FVector Eye = Focus + FVector(-78.0, 0.0, 108.0);
	ACameraActor* Camera = World->SpawnActor<ACameraActor>(Eye, UKismetMathLibrary::FindLookAtRotation(Eye, Focus));
	if (Camera == nullptr || Controller == nullptr)
	{
		UE_LOG(LogPoolTool, Warning, TEXT("[BallInHand] demo: no camera or player controller"));
		return;
	}
	Camera->GetCameraComponent()->SetFieldOfView(55.0f);
	Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
	StandIns.Add(Camera);
	Controller->SetViewTarget(Camera);
}
