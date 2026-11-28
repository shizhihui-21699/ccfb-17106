#!/usr/bin/env python3
"""比较器调用位点审计。

扫描工程内所有传给排序、堆操作、有序容器的比较器位点,
与 comparator_registry 中的登记清单交叉核对,防止新增比较器漏检。

只依赖标准库;建议以 `python3 -I audit_comparator_sites.py <root>` 运行。
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys

# 接受 Compare 的标准库接口。
SITE_PATTERNS = [
    r"std::sort\b",
    r"std::stable_sort\b",
    r"std::partial_sort\b",
    r"std::nth_element\b",
    r"std::make_heap\b",
    r"std::push_heap\b",
    r"std::pop_heap\b",
    r"std::sort_heap\b",
    r"std::priority_queue\b",
    r"std::set\s*<",
    r"std::multiset\s*<",
    r"std::map\s*<",
    r"std::multimap\s*<",
]

# 显式禁止出现的旧版比较器命名(任何非 legacy 目录引用都算违规)。
FORBIDDEN = ("legacy::AlarmComparator", "legacy::PressureComparator")

SKIP_DIRS = {".git", "build", "cmake-build-debug", "out", "__pycache__"}
SOURCE_SUFFIXES = {".cpp", ".cc", ".cxx", ".hpp", ".h", ".hxx"}


def find_sources(root: pathlib.Path) -> list[pathlib.Path]:
    out = []
    for path in root.rglob("*"):
        if any(part in SKIP_DIRS for part in path.parts):
            continue
        if path.is_file() and path.suffix in SOURCE_SUFFIXES:
            out.append(path)
    return sorted(out)


def scan_file(path: pathlib.Path) -> list[dict]:
    text = path.read_text(encoding="utf-8", errors="replace")
    findings = []
    for lineno, line in enumerate(text.splitlines(), start=1):
        stripped = line.lstrip()
        if stripped.startswith("//") or stripped.startswith("*"):
            continue
        for pat in SITE_PATTERNS:
            if re.search(pat, line):
                findings.append({"line": lineno, "pattern": pat, "text": line.strip()})
                break
    return findings


def load_manifest(manifest_path: pathlib.Path) -> dict:
    if not manifest_path.exists():
        return {"comparators": []}
    return json.loads(manifest_path.read_text(encoding="utf-8"))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("root", nargs="?", default=".", help="工程根目录")
    ap.add_argument(
        "--manifest",
        default=None,
        help="比较器登记清单 JSON(默认 <root>/tools/audit/comparator_manifest.json)",
    )
    args = ap.parse_args()

    root = pathlib.Path(args.root).resolve()
    manifest_path = pathlib.Path(args.manifest) if args.manifest else (
        root / "tools" / "audit" / "comparator_manifest.json"
    )
    manifest = load_manifest(manifest_path)
    registered_files = set()
    for item in manifest.get("comparators", []):
        for key in ("source_file", "header"):
            if item.get(key):
                registered_files.add(item[key])
        for p in item.get("used_by", []):
            registered_files.add(p)

    errors: list[str] = []
    warnings: list[str] = []
    site_count = 0

    def is_production(rel: str) -> bool:
        # 生产代码 = src/ 与 include/sis/(legacy 缺陷存档除外)。
        if rel.startswith("src/"):
            return True
        if rel.startswith("include/sis/") and not rel.startswith(
            "include/sis/legacy/"
        ):
            return True
        return False

    for src in find_sources(root):
        rel = src.relative_to(root).as_posix()
        findings = scan_file(src)
        if not findings:
            continue
        text = src.read_text(encoding="utf-8", errors="replace")

        for bad in FORBIDDEN:
            if bad in text and is_production(rel):
                errors.append(
                    f"{rel}: 禁止在生产代码引用缺陷比较器 {bad}"
                )

        for f in findings:
            site_count += 1
            line = f["text"]
            # 默认比较(未显式传比较器)只提示,不阻断。大小写不敏感匹配。
            low = line.lower()
            uses_default = not (
                "comparator" in low or "comp" in low or "less" in low
                or "greater" in low
            )
            if uses_default:
                warnings.append(
                    f"{rel}:{f['line']}: {f['pattern']} 似乎使用默认 operator<,"
                    f" 请确认元素类型自带全序: {line}"
                )

        # 只有生产代码中的显式比较器位点必须在登记清单里出现。
        # 测试代码与检查引擎本身是验证设施,不是被审计的业务位点。
        if not is_production(rel):
            continue
        has_explicit = any(
            ("comparator" in f["text"].lower() or "comp" in f["text"].lower())
            for f in findings
        )
        if has_explicit and rel not in registered_files:
            errors.append(
                f"{rel}: 存在显式比较器位点但未在 comparator_manifest.json 登记"
            )

    print(f"扫描源文件中的排序/堆/有序容器位点: {site_count} 处")
    for w in warnings:
        print(f"  [WARN] {w}")
    for e in errors:
        print(f"  [ERROR] {e}")

    if errors:
        print(f"审计失败: {len(errors)} 个错误, {len(warnings)} 个警告")
        return 1
    print(f"审计通过: 全部显式比较器位点均已登记 ({len(warnings)} 个警告)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
