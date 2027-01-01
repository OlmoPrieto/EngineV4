#!/usr/bin/env python3
"""Wrapper silencioso de CMake + CTest optimizado para minimizar tokens en agentes IA."""

from __future__ import annotations

import argparse
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

BUILD_ERROR_RE = re.compile(
    r"(\berror\s*(?:C\d+|LNK\d+)?:|\bfatal error:|\bundefined reference\b|"
    r"\bunresolved external symbol\b|\bld:\s*error|\bclang\+\+:\s*error|\bFAILED:)",
    re.IGNORECASE,
)
THIRD_PARTY_NOISE_RE = re.compile(
    r"(third_party|thirdparty|external|vendor|_deps)[\\/].*warning",
    re.IGNORECASE,
)
ASAN_START_RE = re.compile(
    r"(==\d+==ERROR:|(?:ERROR|WARNING):\s*(AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|ThreadSanitizer)|"
    r"SUMMARY:\s*(AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|ThreadSanitizer)|"
    r"runtime error:)",
    re.IGNORECASE,
)
CTEST_FAIL_RE = re.compile(
    r"(\*\*\*Failed|\*\*\*Exception|\*\*\*Timeout|Failed\s+\d+\.\d+|"
    r"tests passed,\s*[1-9]\d*\s*tests failed|The following tests FAILED:|"
    r"No tests were found|Assertion .* failed|CHECK\(|REQUIRE\(|EXPECT_|ASSERT_)",
    re.IGNORECASE,
)


def resolve_tool(name: str) -> str:
    found = shutil.which(name)
    if found:
        return found
    if platform.system() == "Darwin":
        mac_path = Path(f"/Applications/CMake.app/Contents/bin/{name}")
        if mac_path.exists():
            return str(mac_path)
    return name


def run_cmd(cmd: list[str], cwd: Path) -> tuple[int, str, float]:
    t0 = time.perf_counter()
    proc = subprocess.run(
        cmd,
        cwd=cwd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    elapsed = time.perf_counter() - t0
    return proc.returncode, proc.stdout, elapsed


def extract_build_errors(output: str, max_lines: int) -> list[str]:
    lines = output.splitlines()
    selected_indices: set[int] = set()
    for idx, line in enumerate(lines):
        if THIRD_PARTY_NOISE_RE.search(line):
            continue
        if BUILD_ERROR_RE.search(line):
            for ctx in range(max(0, idx - 1), min(len(lines), idx + 3)):
                selected_indices.add(ctx)
    if not selected_indices:
        return lines[-max_lines:]
    result = [lines[i] for i in sorted(selected_indices)]
    return result[:max_lines]


def extract_test_errors(output: str, max_lines: int) -> list[str]:
    lines = output.splitlines()
    picked: list[str] = []
    in_asan = False
    asan_frames = 0

    for line in lines:
        if ASAN_START_RE.search(line):
            in_asan = True
            asan_frames = 0
            picked.append(line)
            continue
        if in_asan:
            if line.strip().startswith("#"):
                if asan_frames < 8:
                    picked.append(line)
                    asan_frames += 1
            elif "SUMMARY:" in line or "Direct leak" in line or "Indirect leak" in line:
                picked.append(line)
            elif line.strip().startswith("Shadow bytes"):
                in_asan = False
            continue
        if CTEST_FAIL_RE.search(line):
            picked.append(line)

    if not picked:
        return lines[-max_lines:]
    return picked[:max_lines]


def parse_ctest_summary(output: str) -> str:
    m = re.search(r"(\d+% tests passed,\s*\d+ tests failed out of \d+)", output)
    if m:
        return m.group(1)
    if "No tests were found" in output:
        return "0 tests matched (revisa el regex -t)"
    return "completado"


def run_preset_cycle(
    repo_root: Path,
    log_dir: Path,
    preset: str,
    target: str | None,
    test_regex: str | None,
    run_all_tests: bool,
    configure: bool,
    max_lines: int,
    verbose: bool,
) -> int:
    cmake_bin = resolve_tool("cmake")
    ctest_bin = resolve_tool("ctest")

    if configure:
        rc, out, dt = run_cmd([cmake_bin, "--preset", preset], repo_root)
        (log_dir / f"configure_{preset}.log").write_text(out, encoding="utf-8")
        if rc != 0:
            print(f"[FAIL] configure preset={preset} ({dt:.1f}s) -> .agent_logs/configure_{preset}.log")
            for line in (out.splitlines() if verbose else extract_build_errors(out, max_lines)):
                print(line)
            return rc

    build_cmd = [cmake_bin, "--build", "--preset", preset]
    if target:
        build_cmd += ["--target", target]

    rc, out, dt = run_cmd(build_cmd, repo_root)
    log_file = log_dir / f"build_{preset}.log"
    log_file.write_text(out, encoding="utf-8")
    if rc != 0:
        tgt_label = target or "ALL"
        print(f"[FAIL] build preset={preset} target={tgt_label} ({dt:.1f}s) -> .agent_logs/{log_file.name}")
        for line in (out.splitlines() if verbose else extract_build_errors(out, max_lines)):
            print(line)
        return rc

    tgt_label = target or "ALL"
    print(f"[OK] build preset={preset} target={tgt_label} ({dt:.1f}s)")

    if test_regex or run_all_tests:
        test_cmd = [ctest_bin, "--preset", preset, "--output-on-failure", "--no-tests=error"]
        if test_regex:
            test_cmd += ["-R", test_regex]

        rc, out, dt = run_cmd(test_cmd, repo_root)
        tlog_file = log_dir / f"test_{preset}.log"
        tlog_file.write_text(out, encoding="utf-8")
        summary = parse_ctest_summary(out)
        if rc != 0:
            print(f"[FAIL] ctest preset={preset} ({summary}, {dt:.1f}s) -> .agent_logs/{tlog_file.name}")
            for line in (out.splitlines() if verbose else extract_test_errors(out, max_lines)):
                print(line)
            return rc

        print(f"[OK] ctest preset={preset} ({summary}, {dt:.1f}s)")

    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Build + CTest silencioso para EngineV4.")
    parser.add_argument("-p", "--preset", default="debug", help="Preset CMake (debug, debug-asan, release, debug-ubsan, debug-tsan).")
    parser.add_argument("--target", default=None, help="Target específico a compilar.")
    parser.add_argument("-t", "--test", default=None, help="Patrón regex para ctest -R.")
    parser.add_argument("--all-tests", action="store_true", help="Ejecuta toda la suite de ctest del preset.")
    parser.add_argument("--with-asan", action="store_true", help="Si pasa --preset, ejecuta también debug-asan.")
    parser.add_argument("--configure", action="store_true", help="Lanza cmake --preset antes de compilar.")
    parser.add_argument("--max-lines", type=int, default=30, help="Máximo de líneas de error impresas.")
    parser.add_argument("--verbose", action="store_true", help="Imprime salida completa en caso de fallo.")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    log_dir = repo_root / ".agent_logs"
    log_dir.mkdir(exist_ok=True)

    presets = [args.preset]
    if args.with_asan and "debug-asan" not in presets:
        presets.append("debug-asan")

    for preset in presets:
        rc = run_preset_cycle(
            repo_root=repo_root,
            log_dir=log_dir,
            preset=preset,
            target=args.target,
            test_regex=args.test,
            run_all_tests=args.all_tests,
            configure=args.configure,
            max_lines=args.max_lines,
            verbose=args.verbose,
        )
        if rc != 0:
            return rc

    return 0


if __name__ == "__main__":
    sys.exit(main())