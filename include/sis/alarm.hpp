#pragma once

#include <cstdint>
#include <iosfwd>

namespace sis {

// 稳定的领域标识符,跨扫描周期不变。
using AlarmId   = std::uint32_t;
using ReadingId = std::uint32_t;
// 扫描周期内的触发时刻(逻辑 tick,不使用浮点)。
using Tick      = std::uint64_t;

// 危险等级:底层数值越大越危险。枚举值显式留出间隔,便于以后插入新等级。
enum class Severity : std::uint8_t {
    Low      = 10,
    Medium   = 20,
    High     = 30,
    Critical = 40,
};

// 联锁动作种类:切断阀 / 泄放阀。
enum class ActionKind : std::uint8_t {
    Vent    = 0,  // 泄放
    Isolate = 1,  // 切断
};

const char* toString(Severity s) noexcept;
const char* toString(ActionKind k) noexcept;

// 同一扫描周期内采集到的一条报警。
// seq 为该报警在本周期内的到达序号,全周期唯一,
// 是"同级报警保持原顺序"的唯一合法依据(不能靠比较器里的 <= 实现)。
struct Alarm {
    AlarmId     id{};
    Severity    severity{Severity::Low};
    Tick        trigger_tick{};
    std::uint32_t seq{};
    ActionKind  action{ActionKind::Vent};
};

std::ostream& operator<<(std::ostream& os, const Alarm& a);

}  // namespace sis
