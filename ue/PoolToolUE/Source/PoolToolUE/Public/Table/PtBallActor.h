// Owner: C3 (tables and balls). B1 wrote this stub; the members marked frozen are used by
// other packages (C2 moves balls, C4/C8/C11/C12 find them). C3 adds the rest (mesh, ball
// set materials).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "PtBallActor.generated.h"

UCLASS()
class POOLTOOLUE_API APtBallActor : public AActor
{
	GENERATED_BODY()

public:
	APtBallActor();

	/** Frozen: set up as pooltool's ball BallId of BallSet (unset: plain ball), radius in metres. */
	void SetBall(const FString& InBallId, const TOptional<FString>& InBallSet, double RadiusMetres);

	/** Frozen: pooltool's ball id. */
	const FString& GetBallId() const { return BallId; }

	/** Frozen: the group (viewer's parallel shots; 0 in game mode). */
	int32 Group = 0;

	/** Frozen: radius in centimetres. */
	double GetRadiusCm() const { return RadiusCm; }

	/** Frozen: show or hide (pocketed, off the table). */
	void SetOnTable(bool bOnTable);

protected:
	FString BallId;
	TOptional<FString> BallSet;
	double RadiusCm = 2.8575;
};
