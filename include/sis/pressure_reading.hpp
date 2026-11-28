#pragma once

#include <cstdint>
#include <iosfwd>

namespace sis {

// 稳定的读数标识符。
using ReadingId = std::uint32_t;

// 压力传感器读数。pressure_pa 可能因传感器故障而为 NaN,
// 因此任何使用它的比较器都必须显式处理 NaN,不能直接交给裸的 double 比较。
struct PressureReading {
    ReadingId     id{};
    double        pressure_pa{0.0};
    std::uint64_t sample_tick{};
    std::uint32_t seq{};  // 采样序号,全局唯一,用于最终的全序兜底
};

std::ostream& operator<<(std::ostream& os, const PressureReading& r);

}  // namespace sis
