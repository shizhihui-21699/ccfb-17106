#pragma once

#include "pressure_reading.hpp"
#include "runtime_config.hpp"

#include <cmath>

namespace sis {

// 安全的压力读数比较器。
//
// 旧版直接比较裸 double,遇到 NaN 时:
//   NaN < x、x < NaN、NaN < NaN 全为 false,
//   于是两个含 NaN 的读数会被判为"等价",却又分别与第三方保持小于关系,
//   不可比关系(等价)的传递性被破坏,不满足严格弱序。
//
// 本实现把 NaN 显式归置到一端(默认最后),非 NaN 值走严格小于,
// 最后用全局唯一的 seq 兜底,保证全序。
class PressureComparator {
public:
    explicit PressureComparator(const RuntimeConfig& cfg) noexcept : cfg_(&cfg) {}

    PressureComparator(const PressureComparator&)            = default;
    PressureComparator& operator=(const PressureComparator&) = default;

    [[nodiscard]] bool operator()(const PressureReading& lhs,
                                  const PressureReading& rhs) const noexcept {
        const bool lnan = std::isnan(lhs.pressure_pa);
        const bool rnan = std::isnan(rhs.pressure_pa);
        if (lnan || rnan) {
            if (lnan && rnan) {
                return lhs.seq < rhs.seq;  // 两个 NaN 之间仍保持确定顺序
            }
            // 单个 NaN:nan_first=true 时 NaN 在前,否则在后。
            return cfg_->nan_first ? lnan : rnan;
        }
        if (lhs.pressure_pa != rhs.pressure_pa) {
            return lhs.pressure_pa < rhs.pressure_pa;  // 升序
        }
        return lhs.seq < rhs.seq;  // 相等压力用唯一 seq 兜底
    }

private:
    const RuntimeConfig* cfg_;
};

}  // namespace sis
