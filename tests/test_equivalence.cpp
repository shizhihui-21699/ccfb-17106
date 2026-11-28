// 新旧等价性测试:
// 在"正常输入"(无 NaN、常规配置)下,新比较器的排序结果必须与旧版
// 业务语义完全一致;键完全相同的同级报警必须保持到达原顺序。
// 另对新比较器直接做严格弱序四性质的确定性断言。

#include "test_framework.hpp"

#include "sis/alarm.hpp"
#include "sis/alarm_comparator.hpp"
#include "sis/interlock_scheduler.hpp"
#include "sis/legacy/legacy_comparators.hpp"
#include "sis/pressure_comparator.hpp"
#include "sis/pressure_monitor.hpp"
#include "sis/pressure_reading.hpp"
#include "sis/runtime_config.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

using namespace sis;

namespace {

// 业务真值排序:用显式元组表达需求,不依赖任何被测比较器。
bool businessLess(const RuntimeConfig& cfg, const Alarm& a, const Alarm& b) {
    const Severity sa = cfg.effectiveSeverity(a);
    const Severity sb = cfg.effectiveSeverity(b);
    if (sa != sb) return static_cast<unsigned>(sa) > static_cast<unsigned>(sb);
    if (a.trigger_tick != b.trigger_tick)
        return a.trigger_tick < b.trigger_tick;
    if (a.action != b.action)
        return static_cast<unsigned>(a.action) >
               static_cast<unsigned>(b.action);  // Isolate 在前
    return a.seq < b.seq;
}

}  // namespace

// --- 新报警比较器:四性质在对抗数据池上确定性成立 ---
TEST_CASE(new_alarm_comparator_satisfies_swo_properties) {
    RuntimeConfig cfg;
    cfg.severity_override = {{3, Severity::Critical}, {7, Severity::Low}};
    AlarmComparator comp(cfg);

    std::mt19937_64 rng(42);
    std::vector<Alarm> pool;
    const Severity sevs[4] = {Severity::Low, Severity::Medium, Severity::High,
                              Severity::Critical};
    std::uniform_int_distribution<unsigned> sd(0, 3);
    std::uniform_int_distribution<Tick> td(0, 3);
    for (std::uint32_t i = 0; i < 60; ++i) {
        pool.push_back(Alarm{i % 10, sevs[sd(rng)], td(rng), i,
                             (rng() & 1U) ? ActionKind::Isolate
                                          : ActionKind::Vent});
    }

    for (const auto& a : pool) CHECK(!comp(a, a));

    for (const auto& a : pool)
        for (const auto& b : pool)
            CHECK(!(comp(a, b) && comp(b, a)));

    for (const auto& a : pool)
        for (const auto& b : pool)
            for (const auto& c : pool) {
                if (comp(a, b) && comp(b, c)) CHECK(comp(a, c));
                const bool eq_ab = !comp(a, b) && !comp(b, a);
                const bool eq_bc = !comp(b, c) && !comp(c, b);
                const bool eq_ac = !comp(a, c) && !comp(c, a);
                if (eq_ab && eq_bc) CHECK(eq_ac);
            }
}

// --- 正常输入:新比较器与业务真值逐元素一致(覆盖随机配置)---
TEST_CASE(new_alarm_sort_matches_business_truth) {
    std::mt19937_64 rng(0xBEEF);
    const Severity sevs[4] = {Severity::Low, Severity::Medium, Severity::High,
                              Severity::Critical};

    for (int round = 0; round < 200; ++round) {
        RuntimeConfig cfg;
        if (rng() & 1U) {
            cfg.severity_override.emplace(static_cast<AlarmId>(rng() % 8),
                                          sevs[rng() % 4]);
        }
        std::vector<Alarm> alarms;
        const std::uint32_t n = 1 + rng() % 40;  // 含 16 上下的规模
        std::uniform_int_distribution<Tick> td(0, 5);
        for (std::uint32_t i = 0; i < n; ++i) {
            alarms.push_back(Alarm{i % 8, sevs[rng() % 4], td(rng), i,
                                   (rng() & 1U) ? ActionKind::Isolate
                                                : ActionKind::Vent});
        }

        std::vector<Alarm> got = alarms;
        std::sort(got.begin(), got.end(), AlarmComparator(cfg));

        std::vector<Alarm> want = alarms;
        std::sort(want.begin(), want.end(),
                  [&](const Alarm& a, const Alarm& b) {
                      return businessLess(cfg, a, b);
                  });

        CHECK_EQ(got.size(), want.size());
        for (std::size_t i = 0; i < got.size(); ++i) {
            CHECK_EQ(got[i].seq, want[i].seq);  // seq 唯一,等价于逐元素一致
        }
    }
}

// --- 同级同时刻报警必须保持到达原顺序(旧版想靠 <= 实现的真实需求)---
TEST_CASE(equal_key_alarms_keep_arrival_order) {
    const RuntimeConfig cfg;
    AlarmComparator comp(cfg);
    std::vector<Alarm> alarms;
    for (std::uint32_t i = 0; i < 24; ++i) {
        // 全部同级、同 tick、同动作,唯一区别是 seq(到达顺序)
        alarms.push_back(Alarm{100 + i, Severity::High, 5, i,
                               ActionKind::Isolate});
    }
    std::sort(alarms.begin(), alarms.end(), comp);
    for (std::uint32_t i = 0; i < 24; ++i) CHECK_EQ(alarms[i].seq, i);
}

// --- 安全动作序:切断阀先于同级泄放,且低风险动作不可能越到切断之前 ---
TEST_CASE(scheduler_dispatches_isolate_before_low_risk_vent) {
    RuntimeConfig cfg;
    InterlockScheduler scheduler(cfg);

    std::vector<Alarm> alarms;
    alarms.push_back(Alarm{1, Severity::Low, 1, 0, ActionKind::Vent});
    alarms.push_back(Alarm{2, Severity::Critical, 1, 1, ActionKind::Isolate});
    alarms.push_back(Alarm{3, Severity::High, 1, 2, ActionKind::Vent});
    alarms.push_back(Alarm{4, Severity::Critical, 1, 3, ActionKind::Vent});

    const ScanResult res = scheduler.processScan(alarms);
    CHECK_EQ(res.actions.size(), 4u);
    CHECK_EQ(res.actions[0].alarm_id, 2u);  // Critical 切断最先
    CHECK_EQ(res.actions[0].kind, ActionKind::Isolate);
    CHECK_EQ(res.actions[1].alarm_id, 4u);  // Critical 泄放次之
    CHECK_EQ(res.actions[2].alarm_id, 3u);  // High
    CHECK_EQ(res.actions[3].alarm_id, 1u);  // Low 泄放最后,无法越位

    // 整体动作序必须按等级非递增
    for (std::size_t i = 1; i < res.actions.size(); ++i) {
        CHECK(static_cast<unsigned>(res.actions[i - 1].severity) >=
              static_cast<unsigned>(res.actions[i].severity));
    }
}

// --- 新压力比较器:NaN 归置确定,性质成立,容器/堆行为自洽 ---
TEST_CASE(new_pressure_comparator_handles_nan_and_swo) {
    RuntimeConfig cfg;  // nan_last
    PressureComparator comp(cfg);

    PressureReading a{1, 1.0, 0, 0};
    PressureReading b{2, std::numeric_limits<double>::quiet_NaN(), 1, 1};
    PressureReading c{3, std::numeric_limits<double>::quiet_NaN(), 2, 2};

    CHECK(!comp(a, a));
    CHECK(!comp(b, b));
    CHECK(comp(a, b));   // 正常值在 NaN 前
    CHECK(!comp(b, a));
    CHECK(comp(b, c));   // 两个 NaN 之间由 seq 决定
    CHECK(!comp(c, b));

    PressureMonitor monitor(cfg);
    monitor.ingest(c);
    monitor.ingest(a);
    monitor.ingest(b);
    CHECK(std::is_sorted(monitor.ordered().begin(), monitor.ordered().end(),
                         PressureComparator(cfg)));

    auto heap = monitor.makeMaxPressureHeap();
    CHECK(std::is_heap(heap.begin(), heap.end(), PressureComparator(cfg)));

    // nan_first 策略
    RuntimeConfig first_cfg;
    first_cfg.nan_first = true;
    PressureComparator first_comp(first_cfg);
    CHECK(first_comp(b, a));
    CHECK(!first_comp(a, b));
}

// --- 直接差异测试:在旧版仍良定义的数据域上,新旧输出逐元素一致 ---
// 旧 <= 比较器在"同等级且同 tick"的任意两条之间双向返回 true,属 UB,
// 因此差异比对只在"任意两条都能被 (等级,tick) 区分"的数据上有意义。
// 该域内旧版判定方向与新版一致,本平台实测输出逐元素相同。
// 碰撞域的可移植正确性契约由上面的 business_truth / equal_key 用例保证。
TEST_CASE(new_sort_output_identical_to_legacy_in_well_defined_domain) {
    std::mt19937_64 rng(0x5151);
    const Severity sevs[4] = {Severity::Low, Severity::Medium, Severity::High,
                              Severity::Critical};
    int compared_rounds = 0;
    for (int round = 0; round < 500 && compared_rounds < 100; ++round) {
        const RuntimeConfig cfg;
        std::vector<Alarm> alarms;
        const std::uint32_t n = 1 + rng() % 40;
        // tick 取宽域,降低 (等级,tick) 碰撞概率。
        std::uniform_int_distribution<Tick> td(0, 1'000'000);
        for (std::uint32_t i = 0; i < n; ++i) {
            alarms.push_back(Alarm{i, sevs[rng() % 4], td(rng), i,
                                   (rng() & 1U) ? ActionKind::Isolate
                                                : ActionKind::Vent});
        }
        bool distinguishable = true;
        for (std::size_t i = 0; i < alarms.size() && distinguishable; ++i)
            for (std::size_t j = i + 1; j < alarms.size(); ++j)
                if (alarms[i].severity == alarms[j].severity &&
                    alarms[i].trigger_tick == alarms[j].trigger_tick) {
                    distinguishable = false;
                    break;
                }
        if (!distinguishable) continue;  // 碰撞域:旧版 UB,不参与比对
        ++compared_rounds;

        std::vector<Alarm> via_new = alarms;
        std::vector<Alarm> via_legacy = alarms;
        std::sort(via_new.begin(), via_new.end(), AlarmComparator(cfg));
        std::sort(via_legacy.begin(), via_legacy.end(),
                  legacy::AlarmComparator(cfg));
        CHECK_EQ(via_new.size(), via_legacy.size());
        for (std::size_t i = 0; i < via_new.size(); ++i)
            CHECK_EQ(via_new[i].seq, via_legacy[i].seq);
    }
    CHECK(compared_rounds >= 50);  // 确认确实采样到了足够的无碰撞轮次
}

// --- 碰撞域:新比较器对同级同时刻报警给出确定且稳定的 tie-break ---
// 旧版在此域为 UB;新版必须稳定按 (动作, seq) 排序,重复运行结果一致。
TEST_CASE(new_sort_is_stable_where_legacy_is_ub) {
    const RuntimeConfig cfg;
    AlarmComparator comp(cfg);
    std::mt19937_64 rng(11);
    for (int round = 0; round < 100; ++round) {
        std::vector<Alarm> alarms;
        const std::uint32_t n = 17 + rng() % 20;  // 刻意超过 16 阈值
        for (std::uint32_t i = 0; i < n; ++i)
            alarms.push_back(Alarm{i % 5, Severity::High, 3, i,
                                   (rng() & 1U) ? ActionKind::Isolate
                                                : ActionKind::Vent});
        std::vector<Alarm> first = alarms;
        std::sort(first.begin(), first.end(), comp);
        // 业务约束:等级非递增,且同级同时刻段内动作序正确、seq 升序。
        for (std::size_t i = 1; i < first.size(); ++i) {
            CHECK(static_cast<unsigned>(
                      cfg.effectiveSeverity(first[i - 1])) >=
                  static_cast<unsigned>(cfg.effectiveSeverity(first[i])));
            if (first[i - 1].severity == first[i].severity &&
                first[i - 1].trigger_tick == first[i].trigger_tick &&
                first[i - 1].action == first[i].action) {
                CHECK(first[i - 1].seq < first[i].seq);
            }
        }
        // 确定性:同输入再排一次结果完全相同。
        std::vector<Alarm> second = alarms;
        std::sort(second.begin(), second.end(), comp);
        for (std::size_t i = 0; i < first.size(); ++i)
            CHECK_EQ(first[i].seq, second[i].seq);
    }
}

// --- 无 NaN 时,新压力排序与裸 < 的业务结果一致(浮点等值用 seq 兜底)---
TEST_CASE(new_pressure_sort_matches_legacy_on_clean_data) {
    const RuntimeConfig cfg;
    std::mt19937_64 rng(7);
    std::uniform_real_distribution<double> dist(1.0, 100.0);

    for (int round = 0; round < 100; ++round) {
        std::vector<PressureReading> v;
        const std::uint32_t n = 2 + rng() % 30;
        for (std::uint32_t i = 0; i < n; ++i) {
            double p = dist(rng);
            if (i % 7 == 0) p = 50.0;  // 制造等值碰撞
            v.push_back(PressureReading{i, p, i, i});
        }

        std::vector<PressureReading> got = v;
        std::sort(got.begin(), got.end(), PressureComparator(cfg));

        std::vector<PressureReading> want = v;
        std::sort(want.begin(), want.end(),
                  [](const PressureReading& x, const PressureReading& y) {
                      if (x.pressure_pa != y.pressure_pa)
                          return x.pressure_pa < y.pressure_pa;
                      return x.seq < y.seq;
                  });

        for (std::size_t i = 0; i < got.size(); ++i)
            CHECK_EQ(got[i].seq, want[i].seq);
    }
}
