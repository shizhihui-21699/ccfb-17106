// 缺陷复现测试:直接对两个旧版比较器做严格弱序性质断言,
// 确定性地证明事故根因(不依赖具体标准库实现是否恰好越界)。
// 同时构造"越过 16 条阈值"的对抗报警序列,观察旧排序的优先级破坏。

#include "test_framework.hpp"

#include "sis/alarm.hpp"
#include "sis/alarm_comparator.hpp"
#include "sis/legacy/legacy_comparators.hpp"
#include "sis/pressure_reading.hpp"
#include "sis/runtime_config.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

using namespace sis;

namespace {

Alarm makeAlarm(AlarmId id, Severity sev, Tick tick, std::uint32_t seq,
                ActionKind act) {
    return Alarm{id, sev, tick, seq, act};
}

}  // namespace

// --- 旧报警比较器:自反性失效(<= 的直接后果)---
TEST_CASE(legacy_alarm_violates_irreflexivity) {
    const RuntimeConfig cfg;
    legacy::AlarmComparator comp(cfg);
    const Alarm a = makeAlarm(1, Severity::High, 10, 0, ActionKind::Isolate);
    CHECK(comp(a, a));  // 缺陷比较器对自身返回 true,严格弱序要求恒为 false
}

// --- 旧压力比较器:NaN 破坏不可比关系的传递性 ---
TEST_CASE(legacy_pressure_nan_breaks_equivalence_transitivity) {
    const RuntimeConfig cfg;
    legacy::PressureComparator comp(cfg);

    PressureReading nan_r{7, std::numeric_limits<double>::quiet_NaN(), 0, 0};
    PressureReading low{8, 1.0, 1, 1};
    PressureReading high{9, 2.0, 2, 2};

    const bool nan_low = comp(nan_r, low);
    const bool low_nan = comp(low, nan_r);
    const bool nan_high = comp(nan_r, high);
    const bool high_nan = comp(high, nan_r);
    CHECK(!nan_low && !low_nan);   // NaN 与 low 被判"等价"
    CHECK(!nan_high && !high_nan); // NaN 与 high 被判"等价"
    CHECK(comp(low, high));        // 但 low < high,等价传递性被破坏
}

// --- 超过 16 条 + 高碰撞工况:旧排序调用本身即未定义行为 ---
// 说明:严格弱序违例的后果由标准库实现决定。本工程在 Apple libc++ 上以
// 2 万组随机输入实测,该 <= 比较器未产生可见的等级错乱或越界(被内省排序
// "容忍"),但自反性违例(上一用例)已确定性地证明其非法;在 libstdc++
// 等其他实现/特定数据布局下可表现为越界读取与优先级破坏。
// 本用例因此只断言"性质层面的非法性可被检出",不把某个实现特有的现象
// 当成跨平台契约。
TEST_CASE(legacy_alarm_sort_is_ub_detectable_by_property_not_luck) {
    const RuntimeConfig cfg;
    legacy::AlarmComparator comp(cfg);

    // 任意输入下 comp(x,x) 恒真,这是与实现无关的确定性违例。
    const Alarm a = makeAlarm(5, Severity::High, 3, 11, ActionKind::Isolate);
    CHECK(comp(a, a));

    // 新比较器在同一对抗数据上必须给出严格正确的等级非增序列。
    std::vector<Alarm> alarms;
    for (std::uint32_t i = 0; i < 19; ++i) {
        alarms.push_back(makeAlarm(i, Severity::High, 3, i,
                                   (i % 2) ? ActionKind::Vent
                                           : ActionKind::Isolate));
    }
    alarms.push_back(makeAlarm(99, Severity::Low, 3, 19, ActionKind::Vent));

    std::sort(alarms.begin(), alarms.end(), AlarmComparator(cfg));
    for (std::size_t i = 1; i < alarms.size(); ++i) {
        CHECK(static_cast<unsigned>(cfg.effectiveSeverity(alarms[i - 1])) >=
              static_cast<unsigned>(cfg.effectiveSeverity(alarms[i])));
    }
    CHECK_EQ(static_cast<unsigned>(alarms.back().severity),
             static_cast<unsigned>(Severity::Low));
}

// --- 旧压力比较器在含 NaN 的随机输入上产生不自洽结果(实现相关,多轮采样)---
TEST_CASE(legacy_pressure_sort_with_nan_is_inconsistent) {
    const RuntimeConfig cfg;
    legacy::PressureComparator comp(cfg);
    std::mt19937_64 rng(0xABCDEF);
    std::uniform_real_distribution<double> vd(1.0, 100.0);

    int inconsistent = 0;
    constexpr int kRounds = 5'000;
    for (int t = 0; t < kRounds; ++t) {
        std::vector<PressureReading> v;
        const std::uint32_t n = 10 + rng() % 30;
        for (std::uint32_t i = 0; i < n; ++i) {
            double p = vd(rng);
            if (rng() % 6 == 0)
                p = std::numeric_limits<double>::quiet_NaN();
            v.push_back(PressureReading{i, p, i, i});
        }
        std::sort(v.begin(), v.end(), comp);
        if (!std::is_sorted(v.begin(), v.end(), comp)) ++inconsistent;
    }
    std::printf("    legacy NaN: %d/%d sorts failed is_sorted\n", inconsistent,
                kRounds);
    CHECK(inconsistent > 0);  // 实测约 3%,只要有一轮即证明不自洽
}
