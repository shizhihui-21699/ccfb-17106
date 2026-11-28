// 全部项目比较器的登记实现。
// 每个登记项自带:运行时配置的随机化构造、含对抗样本的数据池生成,
// 以及对 StrictWeakOrderChecker 的调用。这样检查器不依赖任何外部环境,
// 发布版二进制内即可自包含运行。

#include "comparator_registry.hpp"

#include "sis/alarm.hpp"
#include "sis/alarm_comparator.hpp"
#include "sis/legacy/legacy_comparators.hpp"
#include "sis/pressure_comparator.hpp"
#include "sis/pressure_reading.hpp"
#include "sis/runtime_config.hpp"

#include <cmath>
#include <limits>
#include <random>
#include <vector>

namespace sis::check {
namespace {

constexpr std::size_t kAlarmPool    = 80;
constexpr std::size_t kPressurePool = 80;

// ---------- 数据池与运行时配置的随机化生成 ----------

RuntimeConfig makeAlarmConfig(std::mt19937_64& rng) {
    RuntimeConfig cfg;
    cfg.isolate_before_vent_on_tie = (rng() & 1U) != 0;
    // 随机对一部分报警做等级覆写,刻意制造"原值不同、覆写后同级"的碰撞。
    std::uniform_int_distribution<unsigned> sev_dist(0, 3);
    const Severity sevs[4] = {Severity::Low, Severity::Medium, Severity::High,
                              Severity::Critical};
    const std::size_t override_cnt = 1 + rng() % 8;
    for (std::size_t i = 0; i < override_cnt; ++i) {
        cfg.severity_override.emplace(static_cast<AlarmId>(rng() % 24),
                                      sevs[sev_dist(rng)]);
    }
    return cfg;
}

std::vector<sis::Alarm> makeAlarmPool(std::uint64_t seed) {
    std::mt19937_64 rng(seed ^ 0x9E3779B97F4A7C15ULL);
    std::vector<sis::Alarm> pool;
    pool.reserve(kAlarmPool);
    const Severity sevs[4] = {Severity::Low, Severity::Medium, Severity::High,
                              Severity::Critical};
    std::uniform_int_distribution<unsigned> sev_dist(0, 3);
    // tick 只取少量离散值,强制制造大量"同级同时刻"的键碰撞,
    // 这正是旧版 <= 比较器出问题的工况。
    std::uniform_int_distribution<sis::Tick> tick_dist(0, 4);
    std::uniform_int_distribution<unsigned>  act_dist(0, 1);

    for (std::uint32_t i = 0; i < kAlarmPool; ++i) {
        pool.push_back(sis::Alarm{
            /*id*/ i % 24,
            /*severity*/ sevs[sev_dist(rng)],
            /*trigger_tick*/ tick_dist(rng),
            /*seq*/ i,
            /*action*/ act_dist(rng) ? sis::ActionKind::Isolate
                                     : sis::ActionKind::Vent});
    }
    return pool;
}

RuntimeConfig makePressureConfig(std::mt19937_64& rng) {
    RuntimeConfig cfg;
    cfg.nan_first = (rng() & 1U) != 0;
    return cfg;
}

std::vector<sis::PressureReading> makePressurePool(std::uint64_t seed) {
    std::mt19937_64 rng(seed ^ 0xD1B54A32D192ED03ULL);
    std::vector<sis::PressureReading> pool;
    pool.reserve(kPressurePool);
    std::uniform_real_distribution<double> val_dist(0.0, 1'000'000.0);
    std::uniform_int_distribution<unsigned> special_dist(0, 9);

    for (std::uint32_t i = 0; i < kPressurePool; ++i) {
        double v = val_dist(rng);
        const unsigned special = special_dist(rng);
        if (special == 0) {
            v = std::numeric_limits<double>::quiet_NaN();  // ~10% NaN
        } else if (special == 1) {
            v = std::numeric_limits<double>::infinity();
        } else if (special == 2) {
            v = -std::numeric_limits<double>::infinity();
        } else if (special == 3) {
            v = 0.0;  // 强制等值碰撞
        } else if (special == 4) {
            v = 500'000.0;  // 公共值,制造重复键
        }
        pool.push_back(sis::PressureReading{/*id*/ i, /*pressure_pa*/ v,
                                            /*sample_tick*/ i / 3, /*seq*/ i});
    }
    return pool;
}

// ---------- 六个登记项 ----------

CheckReport runNewAlarm(std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    RuntimeConfig cfg = makeAlarmConfig(rng);
    auto pool = makeAlarmPool(seed);
    StrictWeakOrderChecker<sis::Alarm, sis::AlarmComparator> checker(
        "sis::AlarmComparator", std::move(pool), sis::AlarmComparator(cfg), seed);
    return checker.run();
}

CheckReport runLegacyAlarm(std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    RuntimeConfig cfg = makeAlarmConfig(rng);
    auto pool = makeAlarmPool(seed);
    StrictWeakOrderChecker<sis::Alarm, sis::legacy::AlarmComparator> checker(
        "sis::legacy::AlarmComparator", std::move(pool),
        sis::legacy::AlarmComparator(cfg), seed);
    return checker.run();
}

CheckReport runNewPressureLast(std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    RuntimeConfig cfg = makePressureConfig(rng);
    cfg.nan_first = false;
    auto pool = makePressurePool(seed);
    StrictWeakOrderChecker<sis::PressureReading, sis::PressureComparator> checker(
        "sis::PressureComparator(nan_last)", std::move(pool),
        sis::PressureComparator(cfg), seed);
    return checker.run();
}

CheckReport runNewPressureFirst(std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    RuntimeConfig cfg = makePressureConfig(rng);
    cfg.nan_first = true;
    auto pool = makePressurePool(seed);
    StrictWeakOrderChecker<sis::PressureReading, sis::PressureComparator> checker(
        "sis::PressureComparator(nan_first)", std::move(pool),
        sis::PressureComparator(cfg), seed);
    return checker.run();
}

CheckReport runLegacyPressure(std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    RuntimeConfig cfg = makePressureConfig(rng);
    auto pool = makePressurePool(seed);
    StrictWeakOrderChecker<sis::PressureReading, sis::legacy::PressureComparator>
        checker("sis::legacy::PressureComparator", std::move(pool),
                sis::legacy::PressureComparator(cfg), seed);
    return checker.run();
}

// 无覆写的"普通工况"专项:用于和差异测试对齐,证明默认配置下性质同样成立。
CheckReport runNewAlarmPlainConfig(std::uint64_t seed) {
    const RuntimeConfig cfg;
    auto pool = makeAlarmPool(seed);
    StrictWeakOrderChecker<sis::Alarm, sis::AlarmComparator> checker(
        "sis::AlarmComparator(plain_config)", std::move(pool),
        sis::AlarmComparator(cfg), seed);
    return checker.run();
}

}  // namespace

SIS_REGISTER_COMPARATOR(alarm_new, "src/interlock_scheduler.cpp: sortAlarms",
                        New, runNewAlarm)
SIS_REGISTER_COMPARATOR(alarm_new_plain, "src/interlock_scheduler.cpp: sortAlarms",
                        New, runNewAlarmPlainConfig)
SIS_REGISTER_COMPARATOR(alarm_legacy,
                        "include/sis/legacy/legacy_comparators.hpp (forbidden)",
                        Legacy, runLegacyAlarm)
SIS_REGISTER_COMPARATOR(pressure_new_nan_last,
                        "src/pressure_monitor.cpp: ordered containers", New,
                        runNewPressureLast)
SIS_REGISTER_COMPARATOR(pressure_new_nan_first,
                        "src/pressure_monitor.cpp: ordered containers", New,
                        runNewPressureFirst)
SIS_REGISTER_COMPARATOR(pressure_legacy,
                        "include/sis/legacy/legacy_comparators.hpp (forbidden)",
                        Legacy, runLegacyPressure)

}  // namespace sis::check
