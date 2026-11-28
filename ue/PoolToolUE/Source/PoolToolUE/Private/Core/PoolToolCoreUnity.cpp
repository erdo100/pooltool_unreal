// Core (shared, owner: the integrator). Written by A4 as a draft, moved here and compiled
// against Unreal 5.8 by B1; tested by the automation tests in Private/Core/Tests.
//
// Compiles PoolToolCore (ue/PoolToolCore/src, standard C++20) into this module.
// PoolToolUE.Build.cs puts ue/PoolToolCore/src on the private include path, so the
// unity list below is found there; it is the same list build_tests.cmd compiles and
// checks for name clashes. PoolToolCore throws nothing and needs no RTTI, so the
// module's defaults (exceptions and RTTI off) are fine.

#include "PoolToolCoreUnity.inl"
