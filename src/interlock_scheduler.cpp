#include "sis/interlock_scheduler.hpp"

#include "sis/alarm_comparator.hpp"

#include <algorithm>
#include <utility>

namespace sis {

InterlockScheduler::InterlockScheduler(RuntimeConfig cfg) : cfg_(std::move(cfg)) {}

ScanResult InterlockScheduler::processScan(std::vector<Alarm> alarms) const {
    ScanResult result;
    const AlarmComparator comp(cfg_);

    // std::sort 即可:比较器内含唯一 seq 兜底,本身就是全序,
    // 稳定排序不再是正确性前提(同时省去 stable_sort 的额外开销)。
    std::sort(alarms.begin(), alarms.end(), comp);

    result.ordered_alarms = alarms;
    result.actions.reserve(alarms.size());
    for (const Alarm& a : alarms) {
        result.actions.push_back(DispatchedAction{
            a.id, cfg_.effectiveSeverity(a), a.action, a.trigger_tick, a.seq});
    }
    return result;
}

}  // namespace sis
