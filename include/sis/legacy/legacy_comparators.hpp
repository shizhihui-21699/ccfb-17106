#pragma once

// ============================================================================
//  legacy/legacy_comparators.hpp —— 仅用于缺陷复现与新旧差异测试,禁止生产引用
//
//  本头文件中的两个比较器是事故前的原始实现,均不满足 C++ 标准对 Compare
//  的严格弱序要求,用于 std::sort / 有序容器属于未定义行为:
//
//  1) LegacyAlarmComparator 使用 operator<= 实现"同级保持原顺序"。
//     严格弱序要求自反性 comp(x,x)==false,而 <= 使 comp(x,x)==true。
//     libstdc++/libc++ 的 introsort 在元素数超过其小序列插入排序阈值
//     (典型为 16)后进入分区/堆排序路径,非法比较会破坏循环不变量,
//     实测可造成越界读取相邻内存,并把伪造的低风险动作排到切断阀之前。
//
//  2) LegacyPressureComparator 直接比较裸 double。NaN 参与时
//     comp(a,b) 与 comp(b,a) 恒为 false(被当成等价),不可比关系
//     的传递性失效。
//
//  生产代码请使用 sis::AlarmComparator / sis::PressureComparator。
// ============================================================================

#include "sis/alarm.hpp"
#include "sis/pressure_reading.hpp"
#include "sis/runtime_config.hpp"

#include <cmath>

namespace sis::legacy {

class AlarmComparator {
public:
    explicit AlarmComparator(const RuntimeConfig& cfg) noexcept : cfg_(&cfg) {}

    // NOLINTNEXTLINE(bugprone-use-after-move) —— 故意保留的历史缺陷代码
    bool operator()(const Alarm& lhs, const Alarm& rhs) const noexcept {
        const Severity ls = cfg_->effectiveSeverity(lhs);
        const Severity rs = cfg_->effectiveSeverity(rhs);
        if (ls != rs) {
            return static_cast<unsigned>(ls) >= static_cast<unsigned>(rs);
            //                                   ^^ 缺陷:相等的同级项也返回 true
        }
        if (lhs.trigger_tick != rhs.trigger_tick) {
            return lhs.trigger_tick <= rhs.trigger_tick;
            //                          ^^ 缺陷:相同 tick 时返回 true
        }
        return lhs.seq <= rhs.seq;
        //             ^^ 缺陷:整体自反性失效 comp(x,x)==true
    }

private:
    const RuntimeConfig* cfg_;
};

class PressureComparator {
public:
    explicit PressureComparator(const RuntimeConfig& cfg) noexcept : cfg_(&cfg) {}

    bool operator()(const PressureReading& lhs,
                    const PressureReading& rhs) const noexcept {
        (void)cfg_;  // 旧版根本不处理 NaN,也没有任何兜底键
        return lhs.pressure_pa < rhs.pressure_pa;
    }

private:
    const RuntimeConfig* cfg_;
};

}  // namespace sis::legacy
