// Owner: C8 (input and stroke). Stub by B1; C8's to shape. APtGameMode (C9) uses this class
// as its PlayerControllerClass, so the class name is frozen.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"

#include "PtPlayerController.generated.h"

UCLASS()
class POOLTOOLUE_API APtPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	APtPlayerController();
};
