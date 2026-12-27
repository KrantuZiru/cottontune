// A very small test runner. Tests run in parallel, so they must not share state.
#pragma once
#include <cmath>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

struct TestCase { std::string name; std::function<void()> run; };
std::vector<TestCase>& all_tests();
void fail_check(const char* file, int line, const std::string& what);
struct SkipTest { std::string why; };

struct AddTest { AddTest(const char* name, std::function<void()> f) { all_tests().push_back({name, std::move(f)}); } };

#define TEST(name) \
    static void test_##name(); \
    static AddTest add_##name(#name, test_##name); \
    static void test_##name()

#define CHECK(cond) do { if (!(cond)) fail_check(__FILE__, __LINE__, #cond); } while (0)

#define CHECK_NEAR(a, b, tol) do { \
    const double a_ = (a), b_ = (b), t_ = (tol); \
    if (!(std::abs(a_ - b_) <= t_)) { std::ostringstream o_; \
        o_ << #a " = " << a_ << ", expected " << b_ << " +/- " << t_; fail_check(__FILE__, __LINE__, o_.str()); } } while (0)

// op is one of < <= > >=; prints the left value when it fails
#define CHECK_OP(a, op, b) do { \
    const double a_ = (a), b_ = (b); \
    if (!(a_ op b_)) { std::ostringstream o_; \
        o_ << #a " = " << a_ << ", expected " #op " " << b_; fail_check(__FILE__, __LINE__, o_.str()); } } while (0)
