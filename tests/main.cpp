#include <cstring>

#include "TestFramework.h"

int main(int argc, char** argv) {
    int ran = 0, failedTests = 0;
    for (auto& t : allTests()) {
        if (argc > 1 && !std::strstr(t.name, argv[1])) continue;
        int before = failCount();
        t.fn();
        ++ran;
        bool ok = failCount() == before;
        if (!ok) ++failedTests;
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", t.name);
    }
    std::printf("\n%d tests, %d failed, %d failed checks\n", ran, failedTests, failCount());
    return failCount() == 0 ? 0 : 1;
}
