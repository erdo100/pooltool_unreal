// Mock (shared, owner: the integrator). The demo of the skeleton itself, -PtDemo=Core: a small
// UMG panel built in C++, to prove that screenshots show UMG. It is also the example of the
// demo convention (ue_port/WAVE_C.md, section 7): a world subsystem that reacts to
// -PtDemo=<Area> in OnWorldBeginPlay of a game world, builds its scene and logs
// "[<Area>] demo ready".

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Subsystems/WorldSubsystem.h"

#include "PtMockDemo.generated.h"

/** A panel with a title, a line of text and a bar, built in C++ (no widget asset). */
UCLASS()
class UPtCoreDemoWidget : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

UCLASS()
class UPtCoreDemoSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
};
