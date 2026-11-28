// Core (shared, owner: the integrator). The module's log category.
//
// Every package logs to LogPoolTool with a prefix naming its area, for example
// UE_LOG(LogPoolTool, Warning, TEXT("[Link] server exited with code %d"), Code).

#pragma once

#include "CoreMinimal.h"

POOLTOOLUE_API DECLARE_LOG_CATEGORY_EXTERN(LogPoolTool, Log, All);
