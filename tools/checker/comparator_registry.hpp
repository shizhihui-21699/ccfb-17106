#pragma once

// 项目比较器注册表:每一个被传给排序、堆操作或有序容器的比较器,
// 都必须在这里登记一条可在发布二进制中执行的随机化检查。
// tools/audit/audit_comparator_sites.py 会交叉核对调用位点与登记记录。

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "swo_checker.hpp"

namespace sis::check {

enum class ComparatorKind {
    New,     // 生产代码使用的安全比较器,期望检查通过
    Legacy,  // 历史缺陷比较器,仅用于复现,期望检查失败
};

const char* toString(ComparatorKind k) noexcept;

// 类型擦除的检查项:不同元素类型(Alarm / PressureReading / ...)
// 通过模板子类统一接入。
struct Checkable {
    std::string    name;
    std::string    used_at;       // 主要使用位置(供审计报告交叉引用)
    ComparatorKind kind;
    std::function<CheckReport(std::uint64_t seed)> run;

    Checkable(std::string n, std::string site, ComparatorKind k,
              std::function<CheckReport(std::uint64_t)> fn)
        : name(std::move(n)),
          used_at(std::move(site)),
          kind(k),
          run(std::move(fn)) {}
};

class Registry {
public:
    static Registry& instance();

    void add(std::unique_ptr<Checkable> entry) {
        entries_.push_back(std::move(entry));
    }

    [[nodiscard]] const std::vector<std::unique_ptr<Checkable>>& entries() const
        noexcept {
        return entries_;
    }

private:
    Registry() = default;
    std::vector<std::unique_ptr<Checkable>> entries_;
};

// 注册辅助:在 .cpp 中以静态变量触发登记,main 之前完成。
struct Registrar {
    Registrar(std::string name, std::string site, ComparatorKind kind,
              std::function<CheckReport(std::uint64_t)> fn);
};

}  // namespace sis::check

// 便捷注册宏。runner 是一个 (std::uint64_t seed) -> CheckReport 的可调用对象。
#define SIS_REGISTER_COMPARATOR(NAME, SITE, KIND, RUNNER)                 \
    namespace {                                                            \
    const ::sis::check::Registrar registrar_##NAME(                        \
        #NAME, SITE, ::sis::check::ComparatorKind::KIND, RUNNER);         \
    }
