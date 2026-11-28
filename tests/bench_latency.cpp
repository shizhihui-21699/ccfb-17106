// 时延基准:同一批正常报警数据,分别用旧比较器(仅在无碰撞安全数据上,
// 避免触发其 UB)与新比较器排序,比较单周期耗时。
// 验收口径:新比较器的中位耗时不得劣于旧版的 1.25 倍(实际应基本持平,
// 因为两者指令路径几乎相同,且新版允许直接用 std::sort 而非 stable_sort)。

#include "test_framework.hpp"

#include "sis/alarm.hpp"
#include "sis/alarm_comparator.hpp"
#include "sis/legacy/legacy_comparators.hpp"
#include "sis/runtime_config.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

using namespace sis;
using Clock = std::chrono::steady_clock;

namespace {

constexpr std::uint32_t kN = 256;       // 单周期报警数,远超 16 阈值
constexpr int kRounds = 2'000;

std::vector<Alarm> makeDataset(std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    const Severity sevs[4] = {Severity::Low, Severity::Medium, Severity::High,
                              Severity::Critical};
    std::uniform_int_distribution<unsigned> sd(0, 3);
    std::uniform_int_distribution<Tick> td(0, 100'000);
    std::vector<Alarm> v;
    v.reserve(kN);
    // 时延基准使用"宽键域"数据:(等级,tick)几乎不碰撞,
    // 旧 <= 比较器在此数据上行为确定,可安全用于计时对比。
    for (std::uint32_t i = 0; i < kN; ++i) {
        v.push_back(Alarm{i, sevs[sd(rng)], td(rng), i,
                          (rng() & 1U) ? ActionKind::Isolate
                                       : ActionKind::Vent});
    }
    return v;
}

template <class Comp>
double medianNanosPerSort(const std::vector<Alarm>& base, const RuntimeConfig& cfg) {
    std::vector<double> samples;
    samples.reserve(kRounds);
    for (int r = 0; r < kRounds; ++r) {
        std::vector<Alarm> work = base;
        const auto t0 = Clock::now();
        std::sort(work.begin(), work.end(), Comp(cfg));
        const auto t1 = Clock::now();
        samples.push_back(
            std::chrono::duration<double, std::nano>(t1 - t0).count());
    }
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

}  // namespace

TEST_CASE(benchmark_new_vs_legacy_latency) {
    const RuntimeConfig cfg;
    const auto base = makeDataset(0x1234);

    const double legacy_ns =
        medianNanosPerSort<legacy::AlarmComparator>(base, cfg);
    const double new_ns = medianNanosPerSort<AlarmComparator>(base, cfg);
    const double ratio = new_ns / legacy_ns;

    std::printf("    median sort latency over %d alarms: legacy=%.0f ns, "
                "new=%.0f ns, ratio=%.3f\n",
                kN, legacy_ns, new_ns, ratio);
    CHECK(ratio < 1.25);
    CHECK(ratio > 0.0);  // 防退化
}
