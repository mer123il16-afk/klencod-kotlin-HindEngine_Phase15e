#pragma once
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <unistd.h>

struct TestCase { const char* name; std::function<void()> fn; };
inline std::vector<TestCase>& allTests() { static std::vector<TestCase> v; return v; }
inline int& failCount() { static int f = 0; return f; }
struct TestReg { TestReg(const char* n, std::function<void()> f) { allTests().push_back({n, std::move(f)}); } };

#define TEST(name) \
    static void test_##name(); \
    static TestReg reg_##name(#name, test_##name); \
    static void test_##name()

#define CHECK(cond) do { if (!(cond)) { std::printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failCount(); } } while (0)
#define CHECK_EQ(a, b) do { auto _a = (a); auto _b = (b); if (!(_a == _b)) { std::printf("    FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b); ++failCount(); } } while (0)
#define CHECK_NEAR(a, b, eps) do { double _a = (a), _b = (b); if (std::fabs(_a - _b) > (eps)) { std::printf("    FAIL %s:%d: %s ~ %s (%g vs %g)\n", __FILE__, __LINE__, #a, #b, _a, _b); ++failCount(); } } while (0)

// مجلد مؤقت فريد يُحذف عند الخروج
struct TempDir {
    std::filesystem::path path;
    TempDir() {
        static int counter = 0;
        path = std::filesystem::temp_directory_path() / ("hind_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter++));
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~TempDir() { std::error_code ec; std::filesystem::remove_all(path, ec); }
};
