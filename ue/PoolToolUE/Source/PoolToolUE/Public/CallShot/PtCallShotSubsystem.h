// Owner: C12 (call shot and pick ball). B1 wrote the frozen public API (C9 starts it, C8
// feeds the pointer); C12 added the members marked "added by C12".
//
// Call shot: choose a legal target ball (state.legal_targets), then a pocket, send
// call_shot; OnCalled fires when the server accepted. Pick ball: choose the ball to strike
// among state.cueable (null: every ball on the table), no request (the choice goes into
// shoot.cue_ball, which C9 does); OnPicked fires at once.
//
// While active the subsystem listens to C8's OnPointerMoved, OnConfirm and OnCancel
// (Esc steps back from the pocket to the ball choice); it unbinds on End. The decision is
// made from the state it was given, so it needs no ball actors: highlighting is one
// APtCallShotMarker with flat rings. Candidates: thin blue rings; under the pointer: a
// thick orange ring; the chosen ball: a violet double ring; no meaning rests on colour alone.

#pragma once

#include "CoreMinimal.h"
#include "Core/PtLink.h"
#include "Core/PtProtocol.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtCallShotSubsystem.generated.h"

class APtCallShotMarker;

DECLARE_MULTICAST_DELEGATE_TwoParams(FPtOnShotCalled, const FString& /*Ball*/, const FString& /*Pocket*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnCueBallPicked, const FString& /*Ball*/);
/** Added by C12: the server refused the call (or the request failed); the player chooses again. */
DECLARE_MULTICAST_DELEGATE_OneParam(FPtOnCallRejected, const FString& /*Reason*/);
/** Added in wave D: Esc with nothing to step back from (call shot at the ball stage). */
DECLARE_MULTICAST_DELEGATE(FPtOnCallShotBackOut);

/** Added by C12: where the player is in the choice. */
enum class EPtCallShotStage : uint8
{
	Inactive,
	/** Call shot: choosing the target ball. */
	Ball,
	/** Call shot: ball chosen, choosing the pocket. */
	Pocket,
	/** Call shot: call_shot sent, waiting for the answer. */
	Waiting,
	/** Pick ball: choosing the ball to strike. */
	PickBall,
};

UCLASS()
class POOLTOOLUE_API UPtCallShotSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Start choosing ball and pocket (state.call_shot). */
	void BeginCallShot(const FPtState& State);

	/** Start choosing the ball to strike (state.cueable). */
	void BeginPickBall(const FPtState& State);

	void End();
	bool IsActive() const;

	/** Highlight what is under the pointer (world point on the cloth). */
	void HoverAt(const FVector& WorldPoint);

	/** Take the highlighted ball or pocket. */
	void Confirm();

	/** The server accepted the call (call_shot ack ok). The subsystem has ended when this fires. */
	FPtOnShotCalled OnCalled;
	/** The player picked the ball to strike. The subsystem has ended when this fires. */
	FPtOnCueBallPicked OnPicked;

	// -- Added by C12 --------------------------------------------------------------------

	/** The server said no; the choice starts again with the ball. */
	FPtOnCallRejected OnRejected;

	/**
	 * Added in wave D: Esc during a call shot at the ball stage, where there is nothing to
	 * step back from. C9 opens the pause menu on it (C12 runs before C9 on Esc, because it
	 * binds C8's OnCancel later and Unreal calls multicast listeners last bound first).
	 */
	FPtOnCallShotBackOut OnBackOut;

	EPtCallShotStage GetStage() const { return Stage; }

	/** The ball under the pointer, or empty. */
	const FString& GetHoveredBall() const { return HoveredBall; }
	/** The pocket under the pointer, or empty. */
	const FString& GetHoveredPocket() const { return HoveredPocket; }
	/** The ball chosen in the call shot, once the pocket is asked for. */
	const FString& GetSelectedBall() const { return SelectedBall; }
	/** Ids of the balls that can be chosen now. */
	TArray<FString> GetCandidateBalls() const;
	/** Ids of the pockets of the table (empty for a carom table). */
	TArray<FString> GetPockets() const;
	/** Why the last call was refused. */
	const FString& GetLastRejection() const { return LastRejection; }
	/** The highlight actor while active, else null. */
	APtCallShotMarker* GetMarker() const { return Marker; }

	/** Tests: use this link instead of UPtLinkSubsystem's (a world without a game instance has none). */
	void SetLinkForTests(TSharedPtr<IPtLink> InLink) { LinkOverride = MoveTemp(InLink); }

	// USubsystem
	virtual void Deinitialize() override;

private:
	struct FTarget
	{
		FString Id;
		/** World centimetres on the cloth (Z = 0). */
		FVector Location = FVector::ZeroVector;
		double RadiusCm = 0.0;
	};

	void Start(const FPtState& State, EPtCallShotStage NewStage);
	void Bind();
	void Unbind();
	void OnPointerMoved(const FVector& WorldPoint);
	void OnCancelRequested();
	void SendCall();
	void OnCallReply(int32 RequestSerial, bool bOk, const FString& Reason);
	/** The nearest target within tolerance of Point, or null. */
	static const FTarget* Nearest(const TArray<FTarget>& Targets, const FVector& Point, double ToleranceFactor);
	void ResetChoice();
	void UpdateMarker();
	IPtLink* GetLinkPtr() const;

	EPtCallShotStage Stage = EPtCallShotStage::Inactive;
	/** Balls that may be chosen (call shot: legal targets on the table; pick ball: cueable). */
	TArray<FTarget> Balls;
	TArray<FTarget> Pockets;
	FString HoveredBall;
	FString HoveredPocket;
	FString SelectedBall;
	FString LastRejection;
	/** Counts Begin and End, so that an answer to an earlier request is ignored. */
	int32 Serial = 0;

	TSharedPtr<IPtLink> LinkOverride;
	FDelegateHandle PointerHandle;
	FDelegateHandle ConfirmHandle;
	FDelegateHandle CancelHandle;

	UPROPERTY()
	TObjectPtr<APtCallShotMarker> Marker;
};
