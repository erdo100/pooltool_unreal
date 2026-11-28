// Core (shared, owner: the integrator). The primary game module.

#include "Core/PtLog.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogPoolTool);

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, PoolToolUE, "PoolToolUE");
