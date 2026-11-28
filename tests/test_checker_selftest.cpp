// 检查器自检:对人为植入的坏比较器,引擎必须确定性报错;
// 对已知正确的比较器必须通过。防止检查工具本身给出虚假安全感。

#include "test_framework.hpp"

#include "swo_checker.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

using namespace sis::check;

namespace {

struct Item {
    std::uint32_t key;
    double value;
    std::uint32_t id;
};

// 正确:全序比较器。
struct GoodComp {
    bool operator()(const Item& a, const Item& b) const noexcept {
        if (a.key != b.key) return a.key < b.key;
        return a.id < b.id;
    }
};

// 坏样本 1:<= 比较器,自反性失效(对应事故报警比较器)。
struct LessEqualComp {
    bool operator()(const Item& a, const Item& b) const noexcept {
        return a.key <= b.key;
    }
};

// 坏样本 2:裸 double,注入 NaN 后等价传递性失效(对应事故压力比较器)。
struct NakedDoubleComp {
    bool operator()(const Item& a, const Item& b) const noexcept {
        return a.value < b.value;
    }
};

// 坏样本 3:基于循环次序 0<1<2<0 的比较器,直接破坏 < 的传递性。
// 用 (key%3) 的有向环判定:a 恰好在环上领先 b 一步时返回 true。
struct CyclicComp {
    bool operator()(const Item& a, const Item& b) const noexcept {
        const unsigned x = a.key % 3;
        const unsigned y = b.key % 3;
        return (x + 1) % 3 == y;  // 0<1,1<2,2<0 —— 环
    }
};

std::vector<Item> makePool(std::uint64_t seed, bool with_nan) {
    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<std::uint32_t> kd(0, 5);
    std::uniform_real_distribution<double> vd(0, 100);
    std::vector<Item> pool;
    for (std::uint32_t i = 0; i < 60; ++i) {
        double v = vd(rng);
        if (with_nan && (i % 6 == 0))
            v = std::numeric_limits<double>::quiet_NaN();
        pool.push_back(Item{kd(rng), v, i});
    }
    return pool;
}

bool hasViolation(const CheckReport& rep, Property p) {
    return std::any_of(rep.violations.begin(), rep.violations.end(),
                       [&](const Violation& v) { return v.property == p; });
}

}  // namespace

TEST_CASE(checker_accepts_good_comparator) {
    auto rep = StrictWeakOrderChecker<Item, GoodComp>(
        "good", makePool(1, false), GoodComp{}, 1).run();
    CHECK(rep.ok());
}

TEST_CASE(checker_catches_less_equal_irreflexivity) {
    auto rep = StrictWeakOrderChecker<Item, LessEqualComp>(
        "lte", makePool(2, false), LessEqualComp{}, 2).run();
    CHECK(!rep.ok());
    CHECK(hasViolation(rep, Property::Irreflexivity));
}

TEST_CASE(checker_catches_nan_equivalence_break) {
    auto rep = StrictWeakOrderChecker<Item, NakedDoubleComp>(
        "nan", makePool(3, true), NakedDoubleComp{}, 3).run();
    CHECK(!rep.ok());
    CHECK(hasViolation(rep, Property::EquivalenceTransitivity) ||
          hasViolation(rep, Property::LibrarySmoke));
}

TEST_CASE(checker_catches_cyclic_transitivity) {
    auto rep = StrictWeakOrderChecker<Item, CyclicComp>(
        "cyclic", makePool(5, false), CyclicComp{}, 5).run();
    CHECK(!rep.ok());
    CHECK(hasViolation(rep, Property::Transitivity) ||
          hasViolation(rep, Property::Asymmetry) ||
          hasViolation(rep, Property::LibrarySmoke));
}
