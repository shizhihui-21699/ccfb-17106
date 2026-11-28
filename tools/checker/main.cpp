// 比较器严格弱序随机化检查工具。
//
// 用法:
//   comparator_check [--seed N] [--runs R] [--mode new|legacy|all]
//                    [--list] [--json]
//
// 退出码:
//   0  所有"应通过"的比较器(New)检查通过,且 --mode 下无失败项
//   1  发现性质违例
//   2  参数错误
//
// 默认在发布编译(-O2 -DNDEBUG)下运行:检查不依赖调试版标准库,
// 而是直接对发布二进制中实例化的比较器做随机化性质证明。

#include "comparator_registry.hpp"

#include <cstring>
#include <iostream>
#include <string>

using namespace sis::check;

namespace {

struct Args {
    std::uint64_t seed = 0xC0FFEEULL;
    std::size_t   runs = 200;
    bool          legacy_only = false;
    bool          new_only = false;
    bool          list = false;
};

void printUsage() {
    std::cerr
        << "usage: comparator_check [--seed N] [--runs R] "
           "[--mode new|legacy|all] [--list]\n";
}

}  // namespace

int main(int argc, char** argv) {
    Args args;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << name << '\n';
                printUsage();
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--seed") {
            args.seed = std::stoull(next("--seed"));
        } else if (a == "--runs") {
            args.runs = static_cast<std::size_t>(std::stoull(next("--runs")));
        } else if (a == "--mode") {
            const std::string m = next("--mode");
            if (m == "new") {
                args.new_only = true;
            } else if (m == "legacy") {
                args.legacy_only = true;
            } else if (m != "all") {
                std::cerr << "bad --mode: " << m << '\n';
                return 2;
            }
        } else if (a == "--list") {
            args.list = true;
        } else if (a == "--help" || a == "-h") {
            printUsage();
            return 0;
        } else {
            std::cerr << "unknown argument: " << a << '\n';
            printUsage();
            return 2;
        }
    }

    const auto& reg = Registry::instance().entries();
    if (args.list) {
        for (const auto& e : reg) {
            std::cout << toString(e->kind) << '\t' << e->name << '\t'
                      << e->used_at << '\n';
        }
        return 0;
    }

    int failures = 0;
    int executed = 0;
    for (const auto& e : reg) {
        if (args.new_only && e->kind != ComparatorKind::New) continue;
        if (args.legacy_only && e->kind != ComparatorKind::Legacy) continue;

        ++executed;
        bool entry_failed = false;
        // 同一种子基线 + runs 个派生种子;派生方式固定,保证可复现。
        for (std::size_t r = 0; r < args.runs; ++r) {
            const std::uint64_t seed =
                args.seed + static_cast<std::uint64_t>(r) * 0x9E3779B97F4A7C15ULL;
            CheckReport rep = e->run(seed);
            if (!rep.ok()) {
                std::cout << rep.summarize() << '\n';
                entry_failed = true;
                break;  // 首个违例已足够定位,保留可复现 seed
            }
        }
        if (!entry_failed) {
            // 补一行通过摘要(用基线种子的统计口径)。
            CheckReport rep = e->run(args.seed);
            std::cout << "PASS | " << e->name << " | runs=" << args.runs
                      << " | seed=" << args.seed << " | pool=" << rep.pool_size
                      << " | triples=" << rep.triples_checked << '\n';
        } else {
            ++failures;
        }
    }

    std::cout << "----\n"
              << "comparators executed: " << executed
              << ", failed: " << failures << '\n';
    return failures == 0 ? 0 : 1;
}
