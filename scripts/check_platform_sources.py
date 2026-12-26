#!/usr/bin/env python3
"""Verify that source files under src/ are registered across all platform builds.

Checks:
  - Windows: Win/EngineV4.vcxproj
  - Android: Android/app/src/main/cpp/CMakeLists.txt
  - iOS:     iOS/EngineV4.xcodeproj/project.pbxproj (PBXSourcesBuildPhase)
  - macOS:   Mac/build_mac.sh

Usage:
  python scripts/check_platform_sources.py
  python scripts/check_platform_sources.py --strict
"""

from __future__ import annotations

import argparse
import os
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

SOURCE_EXTENSIONS = {".c", ".cc", ".cpp", ".cxx", ".m", ".mm"}

# Files intentionally built only on a subset of platforms.
PLATFORM_ONLY_SOURCES: dict[str, set[str]] = {
    "src/enet/win32.c": {"windows"},
    "src/enet/unix.c": {"android", "ios", "macos"},
    "src/render/backends/metal/MetalDevice.mm": {"ios", "macos"},
    "src/render/backends/metal/MetalDevice.cpp": {"windows", "android"},
}

# Files that compile to an empty translation unit via preprocessor guards on a platform,
# so including them via a wildcard build script (e.g. Mac/build_mac.sh) is harmless.
OPTIONAL_NOOP_SOURCES: dict[str, set[str]] = {
    "src/render/backends/metal/MetalDevice.cpp": {"ios", "macos"},
}

ALL_PLATFORMS = ("windows", "android", "ios", "macos")


def normalize_rel(repo_root: Path, path: Path) -> str:
    return path.resolve().relative_to(repo_root.resolve()).as_posix()


def discover_repo_sources(repo_root: Path) -> set[str]:
    src_root = repo_root / "src"
    discovered: set[str] = set()
    for path in src_root.rglob("*"):
        if path.is_file() and path.suffix.lower() in SOURCE_EXTENSIONS:
            discovered.add(normalize_rel(repo_root, path))
    return discovered


def expected_for_platform(all_sources: set[str], platform: str) -> set[str]:
    expected: set[str] = set()
    for rel_path in all_sources:
        allowed = PLATFORM_ONLY_SOURCES.get(rel_path)
        if allowed is None or platform in allowed:
            expected.add(rel_path)
    return expected


def parse_windows_vcxproj(repo_root: Path) -> tuple[set[str], list[str]]:
    vcxproj = repo_root / "Win" / "EngineV4.vcxproj"
    tree = ET.parse(vcxproj)
    root = tree.getroot()
    ns = {"msb": "http://schemas.microsoft.com/developer/msbuild/2003"}

    src_entries: set[str] = set()
    missing_on_disk: list[str] = []
    for elem in root.findall(".//msb:ClCompile", ns):
        include = elem.attrib.get("Include", "").strip()
        if not include:
            continue
        resolved = (vcxproj.parent / include.replace("\\", "/")).resolve()
        if not resolved.exists():
            missing_on_disk.append(include)
            continue
        rel = normalize_rel(repo_root, resolved)
        if rel.startswith("src/"):
            src_entries.add(rel)
    return src_entries, missing_on_disk


def parse_android_cmake(repo_root: Path) -> tuple[set[str], list[str]]:
    cmake_file = repo_root / "Android" / "app" / "src" / "main" / "cpp" / "CMakeLists.txt"
    text = cmake_file.read_text(encoding="utf-8")

    src_entries: set[str] = set()
    missing_on_disk: list[str] = []
    for match in re.finditer(r'\$\{PROJECT_ROOT\}/(src/[^"\s\)]+)', text):
        rel = match.group(1).replace("\\", "/")
        resolved = (repo_root / rel).resolve()
        if not resolved.exists():
            missing_on_disk.append(rel)
            continue
        if resolved.suffix.lower() in SOURCE_EXTENSIONS:
            src_entries.add(normalize_rel(repo_root, resolved))
    return src_entries, missing_on_disk


def parse_ios_pbxproj(repo_root: Path) -> tuple[set[str], list[str]]:
    pbxproj = repo_root / "iOS" / "EngineV4.xcodeproj" / "project.pbxproj"
    ios_root = repo_root / "iOS"
    text = pbxproj.read_text(encoding="utf-8")

    file_refs: dict[str, str] = {}
    for match in re.finditer(
        r"^\t\t([A-F0-9]{24})\s*(?:/\*.*?\*/\s*)?=\s*\{isa = PBXFileReference;[^}]*?path = ([^;]+); sourceTree = \"<group>\";\s*\};",
        text,
        re.MULTILINE,
    ):
        ref_id = match.group(1)
        ref_path = match.group(2).strip().strip('"')
        file_refs[ref_id] = ref_path

    build_file_to_ref: dict[str, str] = {}
    for match in re.finditer(
        r"^\t\t([A-F0-9]{24})\s*(?:/\*.*?\*/\s*)?=\s*\{isa = PBXBuildFile;\s*fileRef = ([A-F0-9]{24})",
        text,
        re.MULTILINE,
    ):
        build_file_to_ref[match.group(1)] = match.group(2)

    sources_block_match = re.search(
        r"isa = PBXSourcesBuildPhase;.*?files = \((.*?)\);",
        text,
        re.DOTALL,
    )
    if not sources_block_match:
        raise RuntimeError(f"Could not find PBXSourcesBuildPhase in {pbxproj}")

    compiled_build_ids = re.findall(r"([A-F0-9]{24})", sources_block_match.group(1))

    src_entries: set[str] = set()
    missing_on_disk: list[str] = []
    for build_id in compiled_build_ids:
        ref_id = build_file_to_ref.get(build_id)
        if not ref_id or ref_id not in file_refs:
            missing_on_disk.append(f"<unresolved buildFile {build_id}>")
            continue
        resolved = (ios_root / file_refs[ref_id]).resolve()
        if not resolved.exists():
            missing_on_disk.append(file_refs[ref_id])
            continue
        rel = normalize_rel(repo_root, resolved)
        if rel.startswith("src/"):
            src_entries.add(rel)
    return src_entries, missing_on_disk


def parse_macos_script(repo_root: Path, all_sources: set[str]) -> tuple[set[str], list[str]]:
    script = repo_root / "Mac" / "build_mac.sh"
    text = script.read_text(encoding="utf-8")

    # Detect dynamic `find "$PROJECT_DIR/src" -name "*.ext" [! -name "excluded"]` globs used by build_mac.sh.
    src_entries: set[str] = set()
    for match in re.finditer(r'find\s+"\$PROJECT_DIR/src"\s+([^\n|)]+)', text):
        expr = match.group(1)
        inc_match = re.search(r'(?<!!\s)-name\s+"(\*\.[a-zA-Z0-9]+)"', expr)
        if not inc_match:
            continue
        ext = inc_match.group(1)[1:].lower()
        excluded_names = set(re.findall(r'!\s*-name\s+"([^"]+)"', expr))
        for s in all_sources:
            p = Path(s)
            if p.suffix.lower() == ext and p.name not in excluded_names:
                src_entries.add(s)
    return src_entries, []


def main() -> int:
    parser = argparse.ArgumentParser(description="Check source file registration across all platforms.")
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Treat macOS C-source warnings (e.g., src/enet/*.c in Mac/build_mac.sh) as errors.",
    )
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    all_sources = discover_repo_sources(repo_root)

    parsers = {
        "windows": parse_windows_vcxproj,
        "android": parse_android_cmake,
        "ios": parse_ios_pbxproj,
        "macos": lambda root: parse_macos_script(root, all_sources),
    }

    has_errors = False
    has_warnings = False

    print(f"Discovered {len(all_sources)} source files under src/.\n")

    for platform in ALL_PLATFORMS:
        expected = expected_for_platform(all_sources, platform)
        registered, missing_on_disk = parsers[platform](repo_root)

        missing = sorted(expected - registered)
        unexpected = sorted(
            p for p in (registered - expected) if platform not in OPTIONAL_NOOP_SOURCES.get(p, set())
        )

        # On macOS, Mac/build_mac.sh compiles *.cpp and *.mm dynamically; missing *.c (ENet)
        # is reported as a warning unless --strict is passed.
        mac_c_warnings: list[str] = []
        if platform == "macos" and not args.strict:
            mac_c_warnings = [p for p in missing if p.endswith(".c")]
            missing = [p for p in missing if not p.endswith(".c")]

        platform_ok = not missing and not unexpected and not missing_on_disk
        status = "OK" if platform_ok else "FAIL"
        if platform_ok and mac_c_warnings:
            status = "WARN"

        print(f"[{status}] {platform.upper()} ({len(registered)} registered / {len(expected)} expected)")
        for path in missing_on_disk:
            has_errors = True
            print(f"  [STALE]      Listed in build file but missing on disk: {path}")
        for path in missing:
            has_errors = True
            print(f"  [MISSING]    Not registered in {platform} build: {path}")
        for path in unexpected:
            has_errors = True
            print(f"  [UNEXPECTED] Platform-excluded file is registered in {platform}: {path}")
        for path in mac_c_warnings:
            has_warnings = True
            print(f"  [WARN]       C source not matched by Mac/build_mac.sh find globs: {path}")

    print()
    if has_errors:
        print("Platform source sync FAILED. Update the platform build files above.")
        return 1
    if has_warnings:
        print("Platform source sync PASSED with warnings (run with --strict to enforce C sources on macOS).")
        return 0
    print("All platform build files are in sync with src/.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
