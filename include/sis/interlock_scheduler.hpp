#pragma once

#include "alarm.hpp"
#include "runtime_config.hpp"

#include <vector>

namespace sis {

// 一条实际下发的联锁动作记录,按执行顺序追加。
struct DispatchedAction {
    AlarmId      alarm_id;
    Severity     severity;
    ActionKind   kind;
    Tick         trigger_tick;
    std::uint32_t seq;
};

struct ScanResult {
    std::vector<Alarm>            ordered_alarms;
    std::vector<DispatchedAction> actions;
};

// 单扫描周期联锁调度器。
// 配置以快照形式在周期开始时传入,整个排序与下发期间不可变。
class InterlockScheduler {
public:
    explicit InterlockScheduler(RuntimeConfig cfg);

    // 处理一个扫描周期内采集到的报警:
    // 先按 AlarmComparator 全序排序,再依次生成切断/泄放动作。
    [[nodiscard]] ScanResult processScan(std::vector<Alarm> alarms) const;

private:
    RuntimeConfig cfg_;
};

}  // namespace sis
