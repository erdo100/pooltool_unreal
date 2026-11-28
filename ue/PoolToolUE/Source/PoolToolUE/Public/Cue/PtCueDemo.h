// Owner: C4 (cue and cue collision). The demo behind -PtDemo=Cue (ue_port/WAVE_C.md, section 7):
// a table area with a few balls and the cue aimed at the cue ball with elevation and side
// spin, seen from the side. It uses C3's table and balls through their frozen API; where C3
// shows nothing yet (no meshes on the actors) it adds plain stand-ins so that the picture is
// readable either way. Never runs in editor worlds or tests; logs "[Cue] demo ready".

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtCueDemo.generated.h"

UCLASS()
class POOLTOOLUE_API UPtCueDemoSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	void AddStandIns(UWorld& World);
	void AddCamera(UWorld& World, const FVector& CueBall, double AimYawDegrees);

	UPROPERTY()
	TArray<TObjectPtr<AActor>> Props;
};
