#include "comparator_registry.hpp"

namespace sis::check {

const char* toString(Property p) noexcept {
    switch (p) {
        case Property::Irreflexivity:           return "irreflexivity";
        case Property::Asymmetry:               return "asymmetry";
        case Property::Transitivity:            return "transitivity";
        case Property::EquivalenceTransitivity:
            return "equivalence-transitivity";
        case Property::LibrarySmoke:            return "library-smoke";
    }
    return "?";
}

const char* toString(ComparatorKind k) noexcept {
    switch (k) {
        case ComparatorKind::New:    return "new";
        case ComparatorKind::Legacy: return "legacy";
    }
    return "?";
}

Registry& Registry::instance() {
    static Registry reg;
    return reg;
}

Registrar::Registrar(std::string name, std::string site, ComparatorKind kind,
                     std::function<CheckReport(std::uint64_t)> fn) {
    Registry::instance().add(
        std::make_unique<Checkable>(std::move(name), std::move(site), kind,
                                    std::move(fn)));
}

}  // namespace sis::check
