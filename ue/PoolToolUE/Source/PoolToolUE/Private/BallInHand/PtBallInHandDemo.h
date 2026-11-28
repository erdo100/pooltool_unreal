// Owner: C11 (ball in hand). The demo behind -PtMock -PtDemo=BallInHand (ue_port/WAVE_C.md,
// section 7): a game from the mock link with ball in hand, the ball placed by
// UPtBallInHandSubsystem at a free or a blocked spot, seen from behind the head rail.
//
//   -PtBallInHandGame=NINEBALL      the mock's game type (NINEBALL, SNOOKER, THREECUSHION, ...)
//   -PtBallInHandArea=BEHIND_LINE   ANYWHERE, BEHIND_LINE or SEMICIRCLE (default: the game's
//                                   usual one: the kitchen for pool, the D for snooker)
//   -PtBallInHandSpot=free          free, blocked, or pick (several movable balls)
//
// While C3's table and balls are stubs without meshes, the demo puts plain stand-ins in
// (a cloth, rails, spheres on the ball actors); with C3's real ones it adds nothing.
// Logs "[BallInHand] demo ready" when the scene is complete.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtBallInHandDemo.generated.h"

class AActor;

UCLASS()
class UPtBallInHandDemoSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Only with -PtDemo=BallInHand on the command line. */
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	IPtLink* GetLink() const;
	void HandleStatus(EPtLinkStatus Status);
	void StartGame();
	void HandleNewGame(const TPtReply<FPtState>& Reply);
	void HandleState(const FPtState& State);
	void AddStandIns(const FPtState& State, const FPtTableGeometry& Table);
	void ViewFrom(const FVector& Focus);

	FString GameType;
	FString Area;
	FString SpotKind;
	bool bStarted = false;
	bool bReady = false;
	/** The mock link of UPtLinkSubsystem, held weakly so teardown in any order is safe. */
	TWeakPtr<IPtLink> WeakLink;
	FDelegateHandle StatusHandle;
	FDelegateHandle StateHandle;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> StandIns;
};
