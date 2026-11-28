// PoolToolCore: a value or an error message, without exceptions.
//
// Unreal builds modules with exceptions off, so nothing in PoolToolCore throws on bad
// input; functions that can fail return a Result instead.

#pragma once

#include <string>

namespace PoolToolCore
{

template <class T>
struct Result
{
    /** The value; default-constructed when Error is set. */
    T Value{};

    /** Empty on success, otherwise one English sentence that says what is wrong. */
    std::string Error;

    bool Ok() const noexcept { return Error.empty(); }
};

} // namespace PoolToolCore
