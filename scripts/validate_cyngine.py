#!/usr/bin/env python3
"""Build and test CySigyr the way Cyngine compiles it: the engine's pinned Clang 23.1.7, CMake and Ninja, its
toolchain file, its compiler options (CYSIGYR_CYNGINE_STRICT) and its four build tiers (Debug, Development,
Test, Shipping). See docs/BuildManifest.md.

    python scripts/validate_cyngine.py                          # the four tiers on this host
    python scripts/validate_cyngine.py --wsl                    # (Windows) also on Linux, in WSL
    python scripts/validate_cyngine.py --tiers Test Shipping

For each tier, CySokl, CySkalyr and CyKive are compiled first with the same toolchain and their own
<LIB>_CYNGINE_TIER, from the LATEST commit of their checkouts (no pinned version: ../CySokl, ../CySkalyr,
../CyKive, or CYSOKL_SOURCE_DIR / CYSKALYR_SOURCE_DIR / CYKIVE_SOURCE_DIR), into build/deps/ of THIS repository:
nothing is written into the checkouts. CySigyr is then built with its tests, examples and measurements and with
both optional integrations (CYSIGYR_WITH_CYSKALYR, CYSIGYR_WITH_CYKIVE) on, and every test is run.

The engine must have been prepared on this machine (CyngineCore/Scripts/Setup.ps1): the script uses its
toolchain files and never downloads anything. Exit code 0 only if every tier passed.
"""

from __future__ import annotations

import argparse
import os
import platform
import shutil
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from deps import DEPENDENCIES, build_dependencies, print_revisions, source_dir  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
TIERS = ["Debug", "Development", "Test", "Shipping"]
CMAKE_VERSION = "4.5.1"


def log(message: str) -> None:
    print(f"[cysigyr-cyngine] {message}", flush=True)


def run(cmd: list[str], cwd: Path = ROOT) -> None:
    log("$ " + " ".join(cmd))
    subprocess.run(cmd, cwd=str(cwd), check=True)


def default_engine() -> Path:
    env = os.environ.get("CYNGINE_ROOT")
    return Path(env) if env else ROOT.parent / "CyngineCore"


def host_tools(engine: Path) -> tuple[Path, Path, Path, str]:
    """cmake, ctest, toolchain file, platform name."""
    if platform.system() == "Windows":
        bin_dir = engine / "Toolchains" / "cmake" / CMAKE_VERSION / "Win64" / "bin"
        cmake, ctest = bin_dir / "cmake.exe", bin_dir / "ctest.exe"
        name = "Win64"
    elif platform.system() == "Linux":
        bin_dir = Path.home() / ".cyngine" / "toolchains" / "cmake" / CMAKE_VERSION / "Linux64" / "bin"
        cmake, ctest = bin_dir / "cmake", bin_dir / "ctest"
        name = "Linux64"
    else:
        raise SystemExit(f"error: Cyngine builds on Windows and Linux only (this is {platform.system()})")
    chain = engine / "Intermediate" / "Build" / "CyngineServer" / name / "Development" / "Generated" / \
        f"toolchain-{name}.cmake"
    for path in (cmake, ctest, chain):
        if not path.exists():
            raise SystemExit(f"error: {path} is missing: prepare the engine first (Scripts/Setup.ps1)")
    return cmake, ctest, chain, name


def common_args(chain: Path, tier: str) -> list[str]:
    return ["-G", "Ninja", f"-DCMAKE_TOOLCHAIN_FILE={chain}",
            # The tier decides optimisation and NDEBUG; the build type only names the configuration.
            f"-DCMAKE_BUILD_TYPE={'Debug' if tier == 'Debug' else 'RelWithDebInfo'}",
            "-DCMAKE_CXX_STANDARD=20", "-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL",
            "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"]


def build_tier_dependencies(tier: str, engine: Path) -> Path:
    """CySokl, CySkalyr and CyKive compiled for the tier with the engine's toolchain; returns the prefix."""
    cmake, _, chain, name = host_tools(engine)
    build_root = ROOT / "build" / "deps" / f"cyngine-{name.lower()}-{tier.lower()}"
    per_lib = {lib: [f"-D{lib.upper()}_CYNGINE_TIER={tier}"] for lib, _ in DEPENDENCIES}
    return build_dependencies(str(cmake), common_args(chain, tier), build_root, run, per_lib)


def run_tier(tier: str, engine: Path, unity: bool = False) -> None:
    cmake, ctest, chain, name = host_tools(engine)
    prefix = build_tier_dependencies(tier, engine)
    build_dir = ROOT / "build" / "cyngine" / f"{name.lower()}-{tier.lower()}{'-unity' if unity else ''}"
    # Unity: every source of a target compiled as one translation unit (docs/BuildManifest.md).
    unity_args = ["-DCMAKE_UNITY_BUILD=ON", "-DCMAKE_UNITY_BUILD_BATCH_SIZE=0"] if unity else []
    run([str(cmake), "-S", str(ROOT), "-B", str(build_dir), *common_args(chain, tier), *unity_args,
         f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}",
         "-DCYSIGYR_BUILD_TESTS=ON", "-DCYSIGYR_BUILD_EXAMPLES=ON", "-DCYSIGYR_BUILD_MEASUREMENTS=ON",
         "-DCYSIGYR_WITH_CYSKALYR=ON", "-DCYSIGYR_WITH_CYKIVE=ON",
         "-DCYSIGYR_INSTALL=OFF",
         f"-DCYSIGYR_CYNGINE_TIER={tier}"])
    run([str(cmake), "--build", str(build_dir), "--parallel"])
    run([str(ctest), "--test-dir", str(build_dir), "--output-on-failure"])
    exe = build_dir / ("cysigyr_measurements.exe" if platform.system() == "Windows" else "cysigyr_measurements")
    run([str(exe)], cwd=build_dir)


def to_wsl_path(wsl: str, path: Path) -> str:
    return subprocess.run([wsl, "wslpath", "-a", path.resolve().as_posix()], capture_output=True, text=True,
                          check=True).stdout.strip()


def run_wsl(args: argparse.Namespace) -> None:
    wsl = shutil.which("wsl") or shutil.which("wsl.exe")
    if wsl is None:
        raise SystemExit("error: WSL is not available")
    cmd = [wsl, "--cd", to_wsl_path(wsl, ROOT), "--"]
    # Hand the dependency checkouts over explicitly (an environment variable may point elsewhere).
    env_args = [f"{var}={to_wsl_path(wsl, source_dir(lib))}" for lib, var in DEPENDENCIES]
    cmd += ["env", *env_args, "python3", "scripts/validate_cyngine.py",
            "--engine", to_wsl_path(wsl, args.engine), "--tiers", *args.tiers]
    if args.no_unity:
        cmd.append("--no-unity")
    run(cmd)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build and test CySigyr under Cyngine's conditions")
    parser.add_argument("--engine", type=Path, default=default_engine(),
                        help="CyngineCore checkout (default: $CYNGINE_ROOT or ../CyngineCore)")
    parser.add_argument("--tiers", nargs="+", default=TIERS, choices=TIERS)
    parser.add_argument("--wsl", action="store_true", help="Windows: also run the tiers on Linux in WSL")
    parser.add_argument("--no-unity", action="store_true",
                        help="Skip the extra unity-build check (Test tier, all sources of a target in one unit)")
    args = parser.parse_args()

    print_revisions(log)
    rows: list[tuple[str, bool, float]] = []

    def step(label: str, fn) -> None:
        log(f"=== {label}")
        start = time.monotonic()
        try:
            fn()
            ok = True
        except (subprocess.CalledProcessError, SystemExit) as exc:
            log(f"FAILED: {exc}")
            ok = False
        rows.append((label, ok, time.monotonic() - start))

    for tier in args.tiers:
        step(f"{platform.system()} {tier}", lambda t=tier: run_tier(t, args.engine))
    if not args.no_unity:
        step(f"{platform.system()} Test, unity build", lambda: run_tier("Test", args.engine, unity=True))
    if args.wsl and platform.system() == "Windows":
        step("Linux (WSL), every requested tier", lambda: run_wsl(args))

    print("\n" + "=" * 70)
    for label, ok, seconds in rows:
        print(f"  {'PASS' if ok else 'FAIL'}  {label:<48} {seconds:7.1f}s")
    print("=" * 70)
    all_ok = all(ok for _, ok, _ in rows)
    print("CYNGINE VALIDATION " + ("PASSED" if all_ok else "FAILED"))
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
