// A tiny test harness for PoolToolCoreTests: registration, expectations, a runner.
// No framework to install; everything is in this header and TestMain.cpp.

#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace MiniTest
{

enum class Needs
{
    Nothing,
    Fixtures, // the fixture directory written by make_fixtures.py (--fixtures)
    Golden,   // A3's golden fixtures in ue/fixtures (--golden)
};

struct TestCase
{
    const char* Name;
    void (*Function)();
    Needs Requirement;
};

inline std::vector<TestCase>& Registry()
{
    static std::vector<TestCase> Tests;
    return Tests;
}

struct Registrar
{
    Registrar(const char* Name, void (*Function)(), Needs Requirement)
    {
        Registry().push_back(TestCase{Name, Function, Requirement});
    }
};

struct State
{
    int Failures = 0;          // in the running test
    std::string FixtureDir;    // --fixtures
    std::string GoldenDir;     // --golden
};

inline State& Current()
{
    static State Instance;
    return Instance;
}

inline void Fail(const char* File, int Line, const std::string& Message)
{
    ++Current().Failures;
    std::printf("    %s(%d): %s\n", File, Line, Message.c_str());
}

inline std::string Number(double Value)
{
    char Buffer[64];
    std::snprintf(Buffer, sizeof(Buffer), "%.17g", Value);
    return Buffer;
}

} // namespace MiniTest

#define PT_TEST_WITH(Name, Requirement)                                                                       \
    static void Name();                                                                                       \
    static const ::MiniTest::Registrar Name##Registrar(#Name, &Name, Requirement);                            \
    static void Name()

#define PT_TEST(Name) PT_TEST_WITH(Name, ::MiniTest::Needs::Nothing)
#define PT_FIXTURE_TEST(Name) PT_TEST_WITH(Name, ::MiniTest::Needs::Fixtures)
#define PT_GOLDEN_TEST(Name) PT_TEST_WITH(Name, ::MiniTest::Needs::Golden)

#define PT_EXPECT(Condition)                                                                                  \
    do                                                                                                        \
    {                                                                                                         \
        if (!(Condition))                                                                                     \
        {                                                                                                     \
            ::MiniTest::Fail(__FILE__, __LINE__, "expected " #Condition);                                     \
        }                                                                                                     \
    } while (0)

/** Stops the test (returns) when the condition is false. */
#define PT_REQUIRE(Condition)                                                                                 \
    do                                                                                                        \
    {                                                                                                         \
        if (!(Condition))                                                                                     \
        {                                                                                                     \
            ::MiniTest::Fail(__FILE__, __LINE__, "required " #Condition);                                     \
            return;                                                                                           \
        }                                                                                                     \
    } while (0)

#define PT_EXPECT_NEAR(Actual, Expected, Tolerance)                                                           \
    do                                                                                                        \
    {                                                                                                         \
        const double PtActual = static_cast<double>(Actual);                                                  \
        const double PtExpected = static_cast<double>(Expected);                                              \
        if (!(std::abs(PtActual - PtExpected) <= (Tolerance)))                                                \
        {                                                                                                     \
            ::MiniTest::Fail(__FILE__, __LINE__,                                                              \
                             std::string(#Actual " = ") + ::MiniTest::Number(PtActual) + ", expected " +      \
                                 ::MiniTest::Number(PtExpected) + " within " + ::MiniTest::Number(Tolerance)); \
        }                                                                                                     \
    } while (0)

#define PT_EXPECT_CONTAINS(Text, Part)                                                                        \
    do                                                                                                        \
    {                                                                                                         \
        const std::string PtText = (Text);                                                                    \
        if (PtText.find(Part) == std::string::npos)                                                           \
        {                                                                                                     \
            ::MiniTest::Fail(__FILE__, __LINE__,                                                              \
                             std::string(#Text " = \"") + PtText + "\" does not contain \"" + (Part) + "\""); \
        }                                                                                                     \
    } while (0)
