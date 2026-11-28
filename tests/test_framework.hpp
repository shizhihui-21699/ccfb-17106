#pragma once

// 极简测试框架,避免外部依赖。宏返回式断言,失败即记录并继续统计。

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace sis::test {

struct Case {
    std::string name;
    std::function<void()> fn;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) {
        registry().push_back({name, std::move(fn)});
    }
};

inline int& failures() {
    static int n = 0;
    return n;
}

inline int runAll() {
    int failed = 0;
    for (const auto& c : registry()) {
        const int before = failures();
        try {
            c.fn();
        } catch (const std::exception& ex) {
            ++failures();
            std::fprintf(stderr, "  [EXCEPTION] %s: %s\n", c.name.c_str(), ex.what());
        }
        if (failures() == before) {
            std::printf("  PASS  %s\n", c.name.c_str());
        } else {
            std::printf("  FAIL  %s (%d assertion(s))\n", c.name.c_str(),
                        failures() - before);
            ++failed;
        }
    }
    std::printf("%s: %zu case(s), %d failed\n", failed ? "FAILED" : "OK",
                registry().size(), failed);
    return failed ? 1 : 0;
}

}  // namespace sis::test

#define TEST_CASE(NAME)                                                      \
    static void NAME##_body();                                               \
    static ::sis::test::Registrar NAME##_reg(#NAME, NAME##_body);           \
    static void NAME##_body()

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            ++::sis::test::failures();                                       \
            std::fprintf(stderr, "    CHECK failed: %s (%s:%d)\n", #cond,   \
                         __FILE__, __LINE__);                                \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        auto&& va_ = (a);                                                    \
        auto&& vb_ = (b);                                                    \
        if (!(va_ == vb_)) {                                                 \
            ++::sis::test::failures();                                       \
            std::fprintf(stderr, "    CHECK_EQ failed: %s == %s (%s:%d)\n",  \
                         #a, #b, __FILE__, __LINE__);                        \
        }                                                                    \
    } while (0)
