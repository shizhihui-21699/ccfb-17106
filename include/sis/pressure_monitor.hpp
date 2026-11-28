#pragma once

#include "pressure_comparator.hpp"
#include "pressure_reading.hpp"
#include "runtime_config.hpp"

#include <set>
#include <vector>

namespace sis {

// 压力监测器:用有序容器维护读数,供联锁逻辑按压力顺序查询阈值越限项。
// 比较器显式处理 NaN,容器在传感器故障数据下仍保持良定义行为。
class PressureMonitor {
public:
    explicit PressureMonitor(RuntimeConfig cfg);

    void ingest(const PressureReading& r);

    // 重建堆(供周期末批量处理使用),堆操作路径同样使用安全比较器。
    [[nodiscard]] std::vector<PressureReading> makeMaxPressureHeap() const;

    [[nodiscard]] const std::set<PressureReading, PressureComparator>& ordered()
        const noexcept;

    [[nodiscard]] const std::vector<PressureReading>& raw() const noexcept;

private:
    RuntimeConfig                                 cfg_;
    std::set<PressureReading, PressureComparator> ordered_;
    std::vector<PressureReading>                  all_;
};

}  // namespace sis
