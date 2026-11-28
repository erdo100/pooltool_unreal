// PoolToolCoreTests: runs every registered test.
//
//   PoolToolCoreTests [--fixtures <dir>] [--golden <dir>] [--filter <text>]
//
// --fixtures: the directory make_fixtures.py wrote (frames encoded by ptserver and the
// poses expected from them). --golden: A3's ue/fixtures, if it exists. Tests that need
// a directory that was not given are reported as skipped. Exit code 0 when nothing
// failed.

#include <cstdio>
#include <cstring>
#include <exception>
#include <string>

#include "MiniTest.h"

int main(int ArgCount, char** Args)
{
    std::string Filter;
    for (int Index = 1; Index < ArgCount; ++Index)
    {
        const bool HasValue = Index + 1 < ArgCount;
        if (std::strcmp(Args[Index], "--fixtures") == 0 && HasValue)
        {
            MiniTest::Current().FixtureDir = Args[++Index];
        }
        else if (std::strcmp(Args[Index], "--golden") == 0 && HasValue)
        {
            MiniTest::Current().GoldenDir = Args[++Index];
        }
        else if (std::strcmp(Args[Index], "--filter") == 0 && HasValue)
        {
            Filter = Args[++Index];
        }
        else
        {
            std::printf("usage: %s [--fixtures <dir>] [--golden <dir>] [--filter <text>]\n", Args[0]);
            return 2;
        }
    }

    int Passed = 0, Failed = 0, Skipped = 0;
    for (const MiniTest::TestCase& Test : MiniTest::Registry())
    {
        if (!Filter.empty() && std::string(Test.Name).find(Filter) == std::string::npos)
        {
            continue;
        }
        const bool Missing =
            (Test.Requirement == MiniTest::Needs::Fixtures && MiniTest::Current().FixtureDir.empty()) ||
            (Test.Requirement == MiniTest::Needs::Golden && MiniTest::Current().GoldenDir.empty());
        if (Missing)
        {
            std::printf("SKIP %s (%s not given)\n", Test.Name,
                        Test.Requirement == MiniTest::Needs::Fixtures ? "--fixtures" : "--golden");
            ++Skipped;
            continue;
        }
        MiniTest::Current().Failures = 0;
        try
        {
            Test.Function();
        }
        catch (const std::exception& Error)
        {
            MiniTest::Fail(__FILE__, __LINE__, std::string("exception: ") + Error.what());
        }
        catch (...)
        {
            MiniTest::Fail(__FILE__, __LINE__, "unknown exception");
        }
        if (MiniTest::Current().Failures == 0)
        {
            std::printf("PASS %s\n", Test.Name);
            ++Passed;
        }
        else
        {
            std::printf("FAIL %s (%d)\n", Test.Name, MiniTest::Current().Failures);
            ++Failed;
        }
    }
    std::printf("\n%d passed, %d failed, %d skipped\n", Passed, Failed, Skipped);
    return Failed == 0 ? 0 : 1;
}
