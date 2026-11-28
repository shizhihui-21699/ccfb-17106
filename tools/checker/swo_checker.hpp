#pragma once

// 通用比较器严格弱序(SWO)随机化检查引擎。
//
// 验证 C++ 标准 [alg.sorting] 对 Compare 的全部要求:
//   P1 非自反性      comp(a, a) == false
//   P2 不对称性      comp(a,b) => !comp(b,a)
//   P3 传递性        comp(a,b) && comp(b,c) => comp(a,c)
//   P4 不可比传递性  !comp(a,b) && !comp(b,a) 且同样 b~c => a~c
// 另外用同一比较器对 std::sort、堆操作(push_heap/pop_heap/make_heap)、
// std::set/map/multiset、std::priority_queue 做端到端冒烟,
// 确保容器内排序结果与比较器自洽。
//
// 设计目标:不依赖调试版标准库(_GLIBCXX_DEBUG / _LIBCPP_DEBUG),
// 纯靠随机输入 + 性质断言工作,因此可以、也应当在发布编译
// (-O2 -DNDEBUG)下运行,覆盖真实发布二进制中实际实例化的比较器。

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sis::check {

enum class Property {
    Irreflexivity,
    Asymmetry,
    Transitivity,
    EquivalenceTransitivity,
    LibrarySmoke,
};

const char* toString(Property p) noexcept;

struct Violation {
    Property             property;
    std::string          detail;
    std::array<std::size_t, 3> indices{};  // 触发样本在数据池中的下标,便于复现
};

struct CheckReport {
    std::string              comparator_name;
    std::uint64_t            seed{0};
    std::size_t              pool_size{0};
    std::size_t              triples_checked{0};
    std::size_t              pairs_checked{0};
    std::vector<Violation>   violations;

    [[nodiscard]] bool ok() const noexcept { return violations.empty(); }

    [[nodiscard]] std::string summarize() const {
        std::ostringstream os;
        os << (ok() ? "PASS" : "FAIL") << " | " << comparator_name
           << " | seed=" << seed << " | pool=" << pool_size
           << " | pairs=" << pairs_checked << " | triples=" << triples_checked
           << " | violations=" << violations.size();
        if (!ok()) {
            os << '\n';
            for (const auto& v : violations) {
                os << "    - " << toString(v.property) << ": " << v.detail
                   << " (indices=[" << v.indices[0] << ',' << v.indices[1]
                   << ',' << v.indices[2] << "])\n";
            }
        }
        return os.str();
    }
};

// 随机采样三元组时的默认规模:取小池全枚举,大池按上限截断。
struct CheckOptions {
    std::size_t max_triples{200'000};
    std::size_t max_pairs{20'000};
    std::size_t library_smoke_runs{50};
};

// T: 元素类型;C: 比较器类型(Compare)
template <class T, class C>
class StrictWeakOrderChecker {
public:
    StrictWeakOrderChecker(std::string name, std::vector<T> pool, C comp,
                           std::uint64_t seed, CheckOptions opt = {})
        : name_(std::move(name)),
          pool_(std::move(pool)),
          comp_(std::move(comp)),
          rng_(seed),
          seed_(seed),
          opt_(opt) {}

    CheckReport run() {
        CheckReport rep;
        rep.comparator_name = name_;
        rep.seed            = seed_;
        rep.pool_size       = pool_.size();

        checkIrreflexive(rep);
        checkAsymmetry(rep);
        checkTransitivity(rep);
        checkEquivalenceTransitivity(rep);
        checkLibrarySmoke(rep);
        return rep;
    }

private:
    using Idx = std::size_t;

    // 小规模数据池走全枚举,大规模走固定预算随机采样。
    std::vector<std::array<Idx, 3>> sampleTriples(std::size_t budget) {
        const std::size_t n = pool_.size();
        std::vector<std::array<Idx, 3>> out;
        if (n < 40) {
            out.reserve(n * n * n);
            for (Idx i = 0; i < n; ++i)
                for (Idx j = 0; j < n; ++j)
                    for (Idx k = 0; k < n; ++k) out.push_back({i, j, k});
            return out;
        }
        out.reserve(budget);
        std::uniform_int_distribution<Idx> dist(0, n - 1);
        for (std::size_t t = 0; t < budget; ++t) {
            out.push_back({dist(rng_), dist(rng_), dist(rng_)});
        }
        return out;
    }

    std::vector<std::array<Idx, 2>> samplePairs(std::size_t budget) {
        const std::size_t n = pool_.size();
        std::vector<std::array<Idx, 2>> out;
        if (n < 150) {
            for (Idx i = 0; i < n; ++i)
                for (Idx j = 0; j < n; ++j) out.push_back({i, j});
            return out;
        }
        out.reserve(budget);
        std::uniform_int_distribution<Idx> dist(0, n - 1);
        for (std::size_t t = 0; t < budget; ++t) out.push_back({dist(rng_), dist(rng_)});
        return out;
    }

    void checkIrreflexive(CheckReport& rep) {
        for (Idx i = 0; i < pool_.size(); ++i) {
            ++rep.pairs_checked;
            if (comp_(pool_[i], pool_[i])) {
                rep.violations.push_back(
                    {Property::Irreflexivity, "comp(x, x) returned true", {i, i, i}});
                if (rep.violations.size() >= 8) return;
            }
        }
    }

    void checkAsymmetry(CheckReport& rep) {
        for (auto [i, j] : samplePairs(opt_.max_pairs)) {
            ++rep.pairs_checked;
            if (comp_(pool_[i], pool_[j]) && comp_(pool_[j], pool_[i])) {
                rep.violations.push_back(
                    {Property::Asymmetry, "both comp(a,b) and comp(b,a) are true",
                     {i, j, 0}});
                if (rep.violations.size() >= 8) return;
            }
        }
    }

    void checkTransitivity(CheckReport& rep) {
        for (auto [i, j, k] : sampleTriples(opt_.max_triples)) {
            ++rep.triples_checked;
            if (comp_(pool_[i], pool_[j]) && comp_(pool_[j], pool_[k]) &&
                !comp_(pool_[i], pool_[k])) {
                rep.violations.push_back(
                    {Property::Transitivity,
                     "comp(a,b) && comp(b,c) but !comp(a,c)", {i, j, k}});
                if (rep.violations.size() >= 8) return;
            }
        }
    }

    void checkEquivalenceTransitivity(CheckReport& rep) {
        auto equivalent = [&](Idx a, Idx b) {
            return !comp_(pool_[a], pool_[b]) && !comp_(pool_[b], pool_[a]);
        };
        for (auto [i, j, k] : sampleTriples(opt_.max_triples)) {
            ++rep.triples_checked;
            if (equivalent(i, j) && equivalent(j, k) && !equivalent(i, k)) {
                rep.violations.push_back(
                    {Property::EquivalenceTransitivity,
                     "a~b and b~c but a and b are not equivalent (NaN-style break)",
                     {i, j, k}});
                if (rep.violations.size() >= 8) return;
            }
        }
    }

    // 用同一比较器跑一遍标准库中所有接受 Compare 的代表性接口。
    void checkLibrarySmoke(CheckReport& rep) {
        const std::size_t n = pool_.size();
        if (n < 2) return;
        std::uniform_int_distribution<Idx> dist(0, n - 1);

        for (std::size_t run = 0; run < opt_.library_smoke_runs; ++run) {
            std::vector<T> v;
            const std::size_t len = 2 + dist(rng_) % std::min<std::size_t>(n, 64);
            for (std::size_t q = 0; q < len; ++q) v.push_back(pool_[dist(rng_)]);

            // 1) std::sort + is_sorted(用同一比较器复核)
            std::vector<T> sorted = v;
            std::sort(sorted.begin(), sorted.end(), comp_);
            if (!std::is_sorted(sorted.begin(), sorted.end(), comp_)) {
                rep.violations.push_back(
                    {Property::LibrarySmoke, "std::sort result not is_sorted(comp)",
                     {run, 0, 0}});
                return;
            }

            // 2) 堆操作
            std::vector<T> heap = v;
            std::make_heap(heap.begin(), heap.end(), comp_);
            if (!std::is_heap(heap.begin(), heap.end(), comp_)) {
                rep.violations.push_back(
                    {Property::LibrarySmoke, "make_heap result not is_heap(comp)",
                     {run, 0, 0}});
                return;
            }
            T extra = pool_[dist(rng_)];
            heap.push_back(extra);
            std::push_heap(heap.begin(), heap.end(), comp_);
            if (!std::is_heap(heap.begin(), heap.end(), comp_)) {
                rep.violations.push_back({Property::LibrarySmoke,
                                          "push_heap broke heap property", {run, 0, 0}});
                return;
            }
            std::pop_heap(heap.begin(), heap.end(), comp_);
            heap.pop_back();
            if (!std::is_heap(heap.begin(), heap.end(), comp_)) {
                rep.violations.push_back({Property::LibrarySmoke,
                                          "pop_heap broke heap property", {run, 0, 0}});
                return;
            }

            // 3) 有序关联容器(含 multiset 的重复键路径)
            std::set<T, std::reference_wrapper<const C>> set_holder{
                std::cref(comp_)};
            std::multiset<T, std::reference_wrapper<const C>> multiset_holder{
                std::cref(comp_)};
            for (const auto& x : v) {
                set_holder.insert(x);
                multiset_holder.insert(x);
            }
            if (!std::is_sorted(set_holder.begin(), set_holder.end(), comp_) ||
                !std::is_sorted(multiset_holder.begin(), multiset_holder.end(),
                                 comp_)) {
                rep.violations.push_back({Property::LibrarySmoke,
                                          "ordered container iteration not sorted",
                                          {run, 0, 0}});
                return;
            }

            // 4) priority_queue(比较器以引用包装传入,复用同一实例)
            std::priority_queue<T, std::vector<T>, std::reference_wrapper<const C>>
                pq{std::cref(comp_)};
            for (const auto& x : v) pq.push(x);
            T prev = pq.top();
            pq.pop();
            bool pq_ok = true;
            while (!pq.empty()) {
                const T cur = pq.top();
                pq.pop();
                // priority_queue 顶为"最大":相邻元素须满足 comp(cur, prev) 或等价
                if (comp_(prev, cur)) { pq_ok = false; break; }
                prev = cur;
            }
            if (!pq_ok) {
                rep.violations.push_back({Property::LibrarySmoke,
                                          "priority_queue order inconsistent with comp",
                                          {run, 0, 0}});
                return;
            }
        }
    }

    std::string       name_;
    std::vector<T>    pool_;
    C                 comp_;
    std::mt19937_64   rng_;
    std::uint64_t     seed_;
    CheckOptions      opt_;
};

}  // namespace sis::check
