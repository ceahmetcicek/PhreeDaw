#pragma once

// Minimal self-contained test harness for stream 4. No third-party
// dependency: a test is a function registered with PHREE_TEST that throws
// phree::test::Failure (via REQUIRE*) on the first failed expectation.

#include <cstdio>
#include <exception>
#include <sstream>
#include <string>
#include <vector>

namespace phree::test
{

struct Failure
{
    std::string message;
};

struct Case
{
    std::string name;
    void (*fn)();
};

inline std::vector<Case>& cases()
{
    static std::vector<Case> all;
    return all;
}

struct Registrar
{
    Registrar (const char* name, void (*fn)())
    {
        cases().push_back ({ name, fn });
    }
};

inline int runAll()
{
    int failed = 0;

    for (const Case& c : cases())
    {
        try
        {
            c.fn();
            std::printf ("[ ok ] %s\n", c.name.c_str());
        }
        catch (const Failure& f)
        {
            ++failed;
            std::printf ("[FAIL] %s\n       %s\n", c.name.c_str(), f.message.c_str());
        }
        catch (const std::exception& e)
        {
            ++failed;
            std::printf ("[FAIL] %s\n       unexpected exception: %s\n", c.name.c_str(), e.what());
        }
    }

    std::printf ("\n%zu test(s), %d failed\n", cases().size(), failed);
    return failed == 0 ? 0 : 1;
}

} // namespace phree::test

#define PHREE_TEST(name)                                                        \
    static void name();                                                          \
    static const ::phree::test::Registrar name##_registrar (#name, &name);       \
    static void name()

#define REQUIRE_MSG(cond, msg)                                                   \
    do                                                                           \
    {                                                                            \
        if (!(cond))                                                             \
        {                                                                        \
            std::ostringstream os_;                                              \
            os_ << __FILE__ << ':' << __LINE__ << ": " << msg;                   \
            throw ::phree::test::Failure { os_.str() };                          \
        }                                                                        \
    } while (false)

#define REQUIRE(cond) REQUIRE_MSG (cond, #cond)

#define REQUIRE_EQ(a, b)                                                         \
    do                                                                           \
    {                                                                            \
        const auto lhs_ = (a);                                                   \
        const auto rhs_ = (b);                                                   \
        if (!(lhs_ == rhs_))                                                     \
        {                                                                        \
            std::ostringstream os_;                                              \
            os_ << __FILE__ << ':' << __LINE__ << ": " #a " == " #b              \
                << "\n       lhs: " << lhs_                                      \
                << "\n       rhs: " << rhs_;                                     \
            throw ::phree::test::Failure { os_.str() };                          \
        }                                                                        \
    } while (false)
