// Owner: C9 (game flow). Stub by B1.

#include "Game/PtGameMode.h"

#include "Input/PtPlayerController.h"

APtGameMode::APtGameMode()
{
	PlayerControllerClass = APtPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
}
