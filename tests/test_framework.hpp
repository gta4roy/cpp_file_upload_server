#pragma once

#include <cstdlib>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fileserver::test {

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) {
        registry().push_back(TestCase{name, fn});
    }
};

inline int& failure_count() {
    static int count = 0;
    return count;
}

[[noreturn]] inline void fail(const char* file, int line, const char* expression) {
    std::cerr << file << ':' << line << " REQUIRE failed: " << expression << '\n';
    ++failure_count();
    throw std::runtime_error("test assertion failed");
}

inline int run_all() {
    int failed_tests = 0;
    for (const TestCase& test : registry()) {
        failure_count() = 0;
        std::cout << "[ RUN      ] " << test.name << '\n';
        try {
            test.fn();
            if (failure_count() != 0) {
                ++failed_tests;
                std::cout << "[  FAILED  ] " << test.name << '\n';
            } else {
                std::cout << "[       OK ] " << test.name << '\n';
            }
        } catch (const std::exception& ex) {
            ++failed_tests;
            std::cout << "[  FAILED  ] " << test.name << " (" << ex.what() << ")\n";
        }
    }
    std::cout << "====\n";
    std::cout << (registry().size() - static_cast<std::size_t>(failed_tests)) << " passed, "
              << failed_tests << " failed, " << registry().size() << " total\n";
    return failed_tests == 0 ? 0 : 1;
}

}  // namespace fileserver::test

#define TEST(name)                                                                                 \
    static void name();                                                                            \
    static ::fileserver::test::Registrar register_##name(#name, &name);                            \
    static void name()

#define REQUIRE(expr)                                                                              \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            ::fileserver::test::fail(__FILE__, __LINE__, #expr);                                   \
        }                                                                                          \
    } while (0)
