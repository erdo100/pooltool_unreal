// PoolToolCore in one translation unit, for builds that compile it inside another
// project (the Unreal module PoolToolUE includes this file from one .cpp; see
// ue/PoolToolUE/Source/PoolToolUE/Private/Core/). Unreal also merges a module's .cpp files into unity files, so no two
// sources may define the same name in an anonymous namespace; build_tests.cmd compiles
// this file to keep that true. A new source file goes into this list. The extension is
// .inl so that nothing compiles it on its own by accident.

#include "ImageFrame.cpp"
#include "Sampling.cpp"
#include "TrajectoryFrame.cpp"
#include "Units.cpp"
