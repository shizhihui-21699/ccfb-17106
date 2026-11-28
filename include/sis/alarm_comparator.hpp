#pragma once

#include "alarm.hpp"
#include "runtime_config.hpp"

namespace sis {

// 安全的报警比较器(严格弱序,且对全字段唯一的报警构成全序)。
//
// 排序语义(与旧版业务语义保持一致):
//   1. 危险等级高的在前(降序);等级经 RuntimeConfig 覆写后取值。
//   2. 等级相同,触发时间早的在前(升序)。
//   3. 仍相同,按动作种类(默认切断 Isolate 先于泄放 Vent)。
//   4. 仍相同,按到达序号 seq 升序 —— 这才是"同级报警保持原顺序"的
//      正确实现方式:用唯一的稳定键做 tie-break,而不是在比较函数里
//      写 <=(后者违反自反性,属于未定义行为)。
//
// 该类型可安全用于 std::sort / std::stable_sort / std::priority_queue /
// std::set / std::map / std::push_heap 等一切要求 Compare 的接口。
class AlarmComparator {
public:
    explicit AlarmComparator(const RuntimeConfig& cfg) noexcept : cfg_(&cfg) {}

    AlarmComparator(const AlarmComparator&)            = default;
    AlarmComparator& operator=(const AlarmComparator&) = default;

    [[nodiscard]] bool operator()(const Alarm& lhs, const Alarm& rhs) const noexcept {
        const Severity ls = cfg_->effectiveSeverity(lhs);
        const Severity rs = cfg_->effectiveSeverity(rhs);
        if (ls != rs) {
            return static_cast<unsigned>(ls) > static_cast<unsigned>(rs);  // 高危险在前
        }
        if (lhs.trigger_tick != rhs.trigger_tick) {
            return lhs.trigger_tick < rhs.trigger_tick;                   // 早触发在前
        }
        const unsigned la = static_cast<unsigned>(lhs.action);
        const unsigned ra = static_cast<unsigned>(rhs.action);
        if (la != ra) {
            // Isolate(1) 与 Vent(0):默认 Isolate 在前即 la > ra。
            return cfg_->isolate_before_vent_on_tie ? (la > ra) : (la < ra);
        }
        return lhs.seq < rhs.seq;  // 唯一 seq 兜底 => 严格全序,等价关系退化为同一性
    }

private:
    const RuntimeConfig* cfg_;  // 比较器不拥有配置,调用方保证配置在使用期间存活且不变
};

}  // namespace sis
