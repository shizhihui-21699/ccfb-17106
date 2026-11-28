#pragma once

#include "alarm.hpp"

#include <unordered_map>

namespace sis {

// 运行时配置。比较器只允许持有一个在整个排序/容器操作期间不可变的
// 配置快照(每个扫描周期开始时拷贝一份),严禁在排序过程中修改,
// 否则即便比较器代码正确也会破坏严格弱序。
struct RuntimeConfig {
    // 报警级别的运行时覆写(例如工艺旁路、临时升级管控)。
    std::unordered_map<AlarmId, Severity> severity_override;

    // NaN 压力值的归置策略:true 排最前,false(默认)排最后。
    bool nan_first{false};

    // 等级、触发时间均相同时,切断与泄放的先后策略(默认切断优先)。
    bool isolate_before_vent_on_tie{true};

    [[nodiscard]] Severity effectiveSeverity(const Alarm& a) const noexcept {
        if (const auto it = severity_override.find(a.id); it != severity_override.end()) {
            return it->second;
        }
        return a.severity;
    }
};

}  // namespace sis
