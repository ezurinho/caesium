#pragma once

#include <exception>
#include <iostream>
#include <string>
#include <vector>

namespace testing {

using Fn = void (*)();
struct Case {
    const char* name;
    Fn fn;
};

inline std::vector<Case>& cases() {
    static std::vector<Case> list;
    return list;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(const char* name, Fn fn) { cases().push_back({name, fn}); }
};

inline int run_all() {
    int failed_cases = 0;
    for (const auto& item : cases()) {
        const int before = failures();
        try {
            item.fn();
        } catch (const std::exception& error) {
            ++failures();
            std::cerr << "  exception: " << error.what() << "\n";
        } catch (...) {
            ++failures();
            std::cerr << "  unknown exception\n";
        }
        if (failures() != before) {
            ++failed_cases;
            std::cerr << "FAIL " << item.name << "\n";
        } else {
            std::cout << "ok   " << item.name << "\n";
        }
    }
    std::cout << cases().size() << " tests, " << failed_cases << " failed, " << failures()
              << " checks failed\n";
    return failures() == 0 ? 0 : 1;
}

} // namespace testing

#define TEST(name)                                                          \
    static void name();                                                     \
    static ::testing::Registrar registrar_##name(#name, name);              \
    static void name()

#define CHECK(expr)                                                         \
    do {                                                                    \
        if (!(expr)) {                                                      \
            ++::testing::failures();                                        \
            std::cerr << "  check failed: " #expr " (" __FILE__ ":" << __LINE__ << ")\n"; \
        }                                                                   \
    } while (0)
