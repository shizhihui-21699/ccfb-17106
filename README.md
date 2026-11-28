# 化工园区安全联锁系统 —— 比较器严格弱序治理

## 1. 事故根因

C++ 标准要求所有传给 `std::sort`、堆操作(`make_heap/push_heap/pop_heap`)和
有序关联容器(`set/map/multiset/...`)、`priority_queue` 的比较器满足
**严格弱序**(Strict Weak Ordering):

| 性质 | 要求 |
|------|------|
| 非自反性 | `comp(a, a) == false` |
| 不对称性 | `comp(a,b)` 为真则 `comp(b,a)` 为假 |
| 传递性 | `comp(a,b) && comp(b,c) ⇒ comp(a,c)` |
| 不可比传递性 | `a~b && b~c ⇒ a~c`(`a~b` 指两个方向都为假) |

旧代码有两处违例:

1. **报警比较器用 `<=` 实现"同级保持原顺序"**。`comp(x,x)` 返回 `true`,
   非自反性直接失效。元素数超过标准库小序列插入排序阈值(典型 16)进入
   分区/堆路径后,非法比较破坏循环不变量,属于**未定义行为**,在特定实现与
   数据布局下可越界读相邻内存,并把伪造的低风险动作排到切断阀之前。
2. **压力比较器直接比较裸 `double`**。出现 `NaN` 时 `NaN<x`、`x<NaN`、
   `NaN<NaN` 恒为假,两个含 NaN 的读数被判"等价",却又分别与第三方保持
   小于关系,**不可比关系的传递性失效**。

> 关键认知:这两个缺陷在 Apple libc++ 上未必可见——本仓库以 2 万组随机
> 输入实测,`<=` 比较器未产生可见的等级错乱(被内省排序"容忍"),
> UBSan 也**不检测**严格弱序违例。但 UB 性质不依赖实现而改变,移植到
> libstdc++ 或数据布局变化即可显形。因此必须用性质检查,而非"跑着没事"
> 来保证安全。

## 2. 修复方案

### 2.1 用唯一稳定键做 tie-break,而不是 `<=`

`include/sis/alarm_comparator.hpp` 的 `AlarmComparator`,排序键依次为:

1. 危险等级(降序,经运行时配置覆写后取值)
2. 触发 tick(升序)
3. 动作种类(默认切断 `Isolate` 先于泄放 `Vent`)
4. **到达序号 `seq`(升序,全周期唯一)** —— 这才是"同级保持原顺序"的
   正确实现

唯一 `seq` 兜底使比较器构成**严格全序**,等价关系退化为同一性,从根本上
消除碰撞歧义。比较器只持有不可变的 `RuntimeConfig` 快照指针,排序期间
禁止改配置(否则即使代码正确也破坏弱序)。

### 2.2 NaN 显式归置

`include/sis/pressure_comparator.hpp` 的 `PressureComparator`:

- 用 `std::isnan` 识别 NaN,按配置归到一端(`nan_first`/默认置尾)
- 两个 NaN 之间仍由唯一 `seq` 决定顺序
- 非 NaN 值走严格 `<`,相等再用 `seq` 兜底 → 全序

### 2.3 旧实现保留但隔离

`include/sis/legacy/legacy_comparators.hpp` 保留两个缺陷比较器,头文件明确
标注**禁止生产引用**,仅供缺陷复现、检查器自检与差异测试。静态审计脚本
会拦截生产代码对它们的引用。

## 3. 随机化检查工具

`tools/checker/` 是不依赖调试版标准库的通用严格弱序检查引擎,可、也应当
在**发布编译(`-O2 -DNDEBUG`)**下运行,直接验证发布二进制中实际实例化
的比较器。

对每个登记的比较器,在随机化的运行时配置 + 含对抗样本(强制键碰撞、
~10% NaN、±Inf、重复值)的数据池上验证:

- 非自反性、不对称性、`<` 传递性、不可比传递性
- 标准库冒烟:同一比较器跑 `std::sort`、`make/push/pop_heap`、
  `set/multiset`、`priority_queue`,并用 `is_sorted/is_heap` 复核
- 小池全枚举三元组,大池按固定预算随机采样;所有种子派生方式固定,
  违例报告带数据池下标,**同 seed 可精确复现**

### 运行时配置如何处理

比较器常依赖运行时配置,检查器因此把配置也纳入随机化:每个 seed 下随机构造
`RuntimeConfig`(等级覆写表、NaN 策略、tie 动作策略),再在该配置快照上
检查。这样覆盖的是"配置 × 数据"的组合空间,而不是单一固定配置。

### 用法

```bash
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG"
cmake --build build/release

./build/release/comparator_check --list                 # 列出全部登记项
./build/release/comparator_check --mode new --runs 200  # 生产比较器,期望全过
./build/release/comparator_check --mode legacy --runs 20 # 旧比较器,期望失败(退出码1)
./build/release/comparator_check --seed 777 --runs 1    # 固定种子复现
```

### 新增比较器的强制流程

1. 在 `tools/checker/registered_checks.cpp` 用 `SIS_REGISTER_COMPARATOR` 登记
2. 在 `tools/audit/comparator_manifest.json` 补登记清单
3. 运行审计:`python3 -I tools/audit/audit_comparator_sites.py .`
   —— 生产代码中任何未登记的显式比较器位点都会导致审计失败

## 4. "与旧版一致"如何保证

- **正常(无碰撞)报警域**:差异测试
  `new_sort_output_identical_to_legacy_in_well_defined_domain` 逐元素比对,
  新旧输出完全相同。
- **碰撞域**:旧版在此本就是 UB,无可作为基准的"正确顺序";由
  `new_alarm_sort_matches_business_truth`(与独立实现的业务真值元组比对)、
  `equal_key_alarms_keep_arrival_order`、`new_sort_is_stable_where_legacy_is_ub`
  保证新版确定且稳定。
- **处理时延**:`bench_latency.cpp` 对 256 条报警做 2000 轮中位耗时对比,
  新版与旧版持平(实测比值约 0.98–1.12,验收阈值 1.25)。新版用全序比较器
  可直接 `std::sort`,无需 `stable_sort` 的额外开销。

## 5. 验证结果

```
17 个单元/性质/差异/基准用例全部通过(release 与 ASan+UBSan 两种构建)
ctest 3/3 通过,含"旧比较器必须被检查器判失败"的反向用例
生产比较器在发布二进制下 4 项 × 多随机种子全部 PASS
旧报警比较器:被抓出 irreflexivity / asymmetry / library-smoke 违例
旧压力比较器:被抓出 equivalence-transitivity(NaN)/ library-smoke 违例
ASan+UBSan:新代码无内存错误、无未定义行为报告
```

## 6. 目录结构

```
include/sis/
  alarm.hpp / pressure_reading.hpp        领域模型
  runtime_config.hpp                       不可变运行时配置快照
  alarm_comparator.hpp                     安全报警比较器(全序)
  pressure_comparator.hpp                  安全压力比较器(NaN 安全)
  interlock_scheduler.hpp                  单周期联锁调度(排序→切断/泄放)
  pressure_monitor.hpp                     有序容器 + 堆的使用点
  legacy/legacy_comparators.hpp            缺陷存档,禁止生产引用
src/                                       对应实现
tools/checker/
  swo_checker.hpp                          通用 SWO 随机化检查引擎
  comparator_registry.*                    类型擦除注册表
  registered_checks.cpp                    全部比较器登记 + 对抗数据生成
  main.cpp                                 CLI
tools/audit/
  audit_comparator_sites.py                调用位点静态审计(纯标准库,python3 -I)
  comparator_manifest.json                 比较器登记清单
tests/                                     复现/性质/等价/自检/基准
```
