#include "sis/pressure_monitor.hpp"

#include "sis/pressure_comparator.hpp"

#include <algorithm>
#include <utility>

namespace sis {

PressureMonitor::PressureMonitor(RuntimeConfig cfg)
    : cfg_(std::move(cfg)), ordered_(PressureComparator(cfg_)) {}

void PressureMonitor::ingest(const PressureReading& r) {
    ordered_.insert(r);  // std::set,Compare = PressureComparator
    all_.push_back(r);
}

std::vector<PressureReading> PressureMonitor::makeMaxPressureHeap() const {
    std::vector<PressureReading> heap = all_;
    // 升序比较器下 make_heap 的堆顶为最大压力,
    // 与"优先处置最高压力点"的业务语义对应。
    std::make_heap(heap.begin(), heap.end(), PressureComparator(cfg_));
    return heap;
}

const std::set<PressureReading, PressureComparator>& PressureMonitor::ordered()
    const noexcept {
    return ordered_;
}

const std::vector<PressureReading>& PressureMonitor::raw() const noexcept {
    return all_;
}

}  // namespace sis
