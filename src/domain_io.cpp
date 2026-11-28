#include "sis/alarm.hpp"
#include "sis/pressure_reading.hpp"

#include <ostream>

namespace sis {

const char* toString(Severity s) noexcept {
    switch (s) {
        case Severity::Low:      return "Low";
        case Severity::Medium:   return "Medium";
        case Severity::High:     return "High";
        case Severity::Critical: return "Critical";
    }
    return "?";
}

const char* toString(ActionKind k) noexcept {
    switch (k) {
        case ActionKind::Vent:    return "Vent";
        case ActionKind::Isolate: return "Isolate";
    }
    return "?";
}

std::ostream& operator<<(std::ostream& os, const Alarm& a) {
    os << "Alarm{id=" << a.id << ", sev=" << toString(a.severity)
       << ", tick=" << a.trigger_tick << ", seq=" << a.seq
       << ", action=" << toString(a.action) << '}';
    return os;
}

std::ostream& operator<<(std::ostream& os, const PressureReading& r) {
    os << "Reading{id=" << r.id << ", p=" << r.pressure_pa
       << ", tick=" << r.sample_tick << ", seq=" << r.seq << '}';
    return os;
}

}  // namespace sis
