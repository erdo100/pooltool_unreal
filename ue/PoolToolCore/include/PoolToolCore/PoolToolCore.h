// PoolToolCore: engine-independent C++ for pooltool's Unreal front end.
//
// Standard C++20 and the standard library only; no Unreal headers, no exceptions
// thrown, no RTTI needed, so the same sources build in the test executable here and
// inside the Unreal module PoolToolUE (ue/PoolToolUE/Source/PoolToolUE). The contract it implements is
// ue_port/CONTRACT.md: the trajectory frame (section 4), the axis and unit conversion
// (4.4), playback (4.3) and the image frame (5).

#pragma once

#include "PoolToolCore/ImageFrame.h"
#include "PoolToolCore/Result.h"
#include "PoolToolCore/Sampling.h"
#include "PoolToolCore/TrajectoryFrame.h"
#include "PoolToolCore/Units.h"
#include "PoolToolCore/VectorMath.h"
