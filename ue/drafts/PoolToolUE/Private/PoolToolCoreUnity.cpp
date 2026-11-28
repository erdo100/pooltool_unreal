// DRAFT (wave A, package A4): not compiled against Unreal, not tested in Unreal.
//
// Compiles PoolToolCore (ue/PoolToolCore/src, standard C++20) into this module.
// PoolToolUE.Build.cs puts ue/PoolToolCore/src on the private include path, so the
// unity list below is found there; it is the same list build_tests.cmd compiles and
// checks for name clashes. PoolToolCore throws nothing and needs no RTTI, so the
// module's defaults (exceptions and RTTI off) are fine.

#include "PoolToolCoreUnity.inl"
