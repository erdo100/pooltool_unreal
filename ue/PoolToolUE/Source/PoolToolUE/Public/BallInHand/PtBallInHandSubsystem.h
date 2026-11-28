// Owner: C11 (ball in hand). B1 wrote this stub; the public API below is frozen for wave C
// (C9 starts it, C8 feeds the pointer). C11 moves the ball with the pointer inside the
// allowed area (state.ball_in_hand: ANYWHERE, BEHIND_LINE, SEMICIRCLE; state.movable),
// shows whether the spot is free, and places it through the link (place_cue_ball); the
// server decides legality.
//
// How a turn goes (pooltool's ani/modes/ball_in_hand.py):
//   Begin(State)  takes the one movable ball (usually the cue ball) and puts it at the
//                 nearest free spot of the area; with several movable balls (movable null,
//                 pooltool's play without rules) the pointer first picks one (stage Pick,
//                 Confirm takes it). While active it listens to C8's OnPointerMoved and
//                 OnConfirm, and only then.
//   MoveTo        the ball follows the pointer, clamped into the area; the marker shows
//                 free (closed blue ring) or blocked (broken orange ring with an X), and
//                 OnSpotChanged says why.
//   Confirm       on a free spot sends place_cue_ball. ok: the ball stays there, OnPlaced,
//                 the turn ends, OnFinished. Not ok, or an error: OnPlaced with the reason,
//                 the spot shows refused, the player keeps placing. On a blocked spot
//                 nothing is sent; OnPlaced reports the local reason (ok false).
//   End           stops without placing; the ball goes back to where the state has it.
// The HUD hint and the phase change are C9's (it binds OnPlaced and OnFinished).

#pragma once

#include "CoreMinimal.h"
#include "BallInHand/PtBallInHandArea.h"
#include "Core/PtLink.h"
#include "Core/PtProtocol.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtBallInHandSubsystem.generated.h"

class APtBallInHandMarker;

DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnBallPlaced, const FPtPlaceCueBallAck& /*Ack*/);
DECLARE_MULTICAST_DELEGATE(FPtOnBallInHandEvent);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnBallInHandSpot, const FPtBallInHandSpot& /*Spot*/);

/** Where a ball-in-hand turn stands (C11). */
enum class EPtBallInHandStage : uint8
{
	/** Not active. */
	Inactive,
	/** Several balls may be moved: the pointer chooses one, Confirm picks it up. */
	Pick,
	/** The ball follows the pointer; Confirm sends place_cue_ball. */
	Place,
	/** place_cue_ball is sent; the ball waits for the answer. */
	Waiting,
};

UCLASS()
class POOLTOOLUE_API UPtBallInHandSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Start placing State's cue ball (or another movable ball). */
	void Begin(const FPtState& State);

	/** Stop without placing. */
	void End();

	bool IsActive() const;

	/** Move the ball under the pointer (world point on the cloth). */
	void MoveTo(const FVector& WorldPoint);

	/** Place it here: sends place_cue_ball; OnPlaced reports the answer, OnFinished follows if ok. */
	void Confirm();

	FPtOnBallPlaced OnPlaced;
	/** The ball is placed (ok) and the phase may end. */
	FPtOnBallInHandEvent OnFinished;

	// -- Added by C11 (not frozen) ---------------------------------------------------------

	/** The spot turned free or blocked, or the reason changed. */
	FPtOnBallInHandSpot OnSpotChanged;

	/** Use this link instead of UPtLinkSubsystem's (tests and tools); null goes back to it. */
	void SetLink(TSharedPtr<IPtLink> InLink);

	EPtBallInHandStage GetStage() const { return Stage; }

	/** The ball being placed; empty while picking or inactive. */
	const FString& GetBallId() const { return BallId; }

	/** Pick stage: the ball Confirm would pick up. */
	const FString& GetHighlightedBall() const { return Highlighted; }

	/** Where the ball is now (pooltool metres), as it would be sent. */
	FPtVec2 GetPosition() const { return Candidate; }

	/** Whether the current spot is free, and why not. */
	const FPtBallInHandSpot& GetSpot() const { return Spot; }

	/** The area of this turn. */
	const FPtBallInHandArea& GetArea() const { return Area; }

	/** The marker on the cloth (spawned on the first Begin), or null. */
	APtBallInHandMarker* GetMarker() const { return Marker; }

	// USubsystem
	virtual void Deinitialize() override;

private:
	IPtLink* ResolveLink() const;
	TOptional<FPtTableGeometry> ResolveGeometry(const FPtState& InState) const;
	void StartPlacing(const FString& Id);
	void UpdatePick(const FPtVec2& Pointer);
	void ApplyCandidate();
	void SetSpot(const FPtBallInHandSpot& NewSpot);
	void ShowSpot();
	void MoveBallActor(const FString& Id, const PoolToolCore::PtVector& Position, bool bVisible) const;
	void RestoreBall();
	void Stop();
	void BindInput();
	void UnbindInput();
	void HandlePointerMoved(const FVector& WorldPoint);
	void HandleConfirm();
	void HandleReply(int32 RequestSerial, const TPtReply<FPtPlaceCueBallAck>& Reply);
	APtBallInHandMarker* EnsureMarker();
	/** The current position of a state ball as a world location (ball centre). */
	TOptional<FVector> BallLocation(const FString& Id) const;

	bool bActive = false;
	EPtBallInHandStage Stage = EPtBallInHandStage::Inactive;
	/** Bumped by every Begin: answers to an older turn are dropped. */
	int32 Serial = 0;

	FPtState State;
	FPtBallInHandArea Area;
	FString BallId;
	FString Highlighted;
	double RadiusM = 0.0;
	FPtVec2 Candidate;
	FPtBallInHandSpot Spot;

	TSharedPtr<IPtLink> LinkOverride;
	FDelegateHandle PointerHandle;
	FDelegateHandle ConfirmHandle;

	UPROPERTY()
	TObjectPtr<APtBallInHandMarker> Marker;
};
