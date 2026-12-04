#!/usr/bin/env python3
"""Installs CySigyr, with both optional integrations (CYSIGYR_WITH_CYSKALYR, CYSIGYR_WITH_CYKIVE), into the official
prefixes of this checkout, mirroring the prefixes of the sibling CySokl / CySkalyr / CyKive packages
(scripts/prefixes.py):

  build/install                      Windows (cl), static, against their build/install
  build/install-shared               Windows (cl), DLLs, against their build/install-shared
  build/install-linux                Linux (WSL on Windows), static, against their build/install-linux
  build/install-linux-shared         Linux, shared objects, against their build/install-linux-shared
  build/install-android-arm64-v8a    Android arm64-v8a (NDK), static, against their build/install-android-arm64-v8a

Every sibling prefix must announce the version of its checkout. For each variant CySigyr is configured in Release
with its tests (warnings as errors), built, its tests run (Android: built, not run), installed into
build/<prefix>.staging, and the installed package verified there: tests/consumer is configured with the expected
version, built with warnings as errors and run (Android: built only). Only then are the staged files copied over the
official prefix one by one. An official prefix is never deleted; files present only in it are listed, not removed.

Usage: python scripts/install_prefixes.py [--only windows-static,windows-shared,linux,linux-shared,android]
"""

from __future__ import annotations

import argparse
import platform
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from build import ROOT, build_environment, log, run, tool, with_runtime_path  # noqa: E402
from build_android import ANDROID_VARIANT, android_args, find_ndk  # noqa: E402
from prefixes import print_prefixes, version_of_checkout  # noqa: E402

BUILD = ROOT / "build"
CONSUMER = ROOT / "tests" / "consumer"
IS_WINDOWS = platform.system() == "Windows"
OPTIONS = ["-DCMAKE_BUILD_TYPE=Release", "-DCYSIGYR_WITH_CYSKALYR=ON", "-DCYSIGYR_WITH_CYKIVE=ON",
           "-DCYSIGYR_BUILD_TESTS=ON", "-DCYSIGYR_BUILD_EXAMPLES=OFF", "-DCYSIGYR_BUILD_MEASUREMENTS=OFF",
           "-DCYSIGYR_WARNINGS_AS_ERRORS=ON", "-DCYSIGYR_INSTALL=ON"]


class Failure(Exception):
    pass


def expected_version() -> str:
    version = version_of_checkout(ROOT)
    if version is None:
        raise Failure("cannot read CySigyr's version from CMakeLists.txt")
    return f"-DCYSIGYR_EXPECTED_VERSION={version}"


def promote(staging: Path, official: Path) -> str:
    """Copies every staged file over the official prefix (never deletes anything)."""
    staged = sorted(p for p in staging.rglob("*") if p.is_file())
    for src in staged:
        dst = official / src.relative_to(staging)
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
    names = {p.relative_to(staging) for p in staged}
    extra = sorted(str(p.relative_to(official)) for p in official.rglob("*")
                   if p.is_file() and p.relative_to(official) not in names)
    note = f"; {len(extra)} older file(s) only in the official prefix kept: {', '.join(extra[:5])}" if extra else ""
    return f"{len(staged)} files installed into {official.relative_to(ROOT)}{note}"


def fresh(path: Path) -> Path:
    """A staging or build directory of this script (never an official prefix), emptied."""
    if path.exists():
        shutil.rmtree(path)
    return path


def windows_variant(name: str, shared: bool) -> str:
    if not IS_WINDOWS:
        raise Failure("Windows only")
    deps = print_prefixes(log, name)
    env = build_environment()
    cmake = tool("cmake", env)
    staging = fresh(BUILD / f"{name}.staging")
    bdir = BUILD / f"prefix-{name}"
    prefix_path = ";".join(p.as_posix() for p in deps)
    run([cmake, "-S", str(ROOT), "-B", str(bdir), "-G", "Ninja", "-DCMAKE_CXX_COMPILER=cl", "-DCMAKE_C_COMPILER=cl",
         *OPTIONS, f"-DCYSIGYR_BUILD_SHARED={'ON' if shared else 'OFF'}", f"-DCMAKE_PREFIX_PATH={prefix_path}"], env)
    run([cmake, "--build", str(bdir), "--parallel"], env)
    run_env = with_runtime_path(env, deps)
    run([tool("ctest", env), "--test-dir", str(bdir), "--output-on-failure"], run_env)
    run([cmake, "--install", str(bdir), "--prefix", str(staging)], env)
    cdir = fresh(BUILD / f"consumer-{name}")
    run([cmake, "-S", str(CONSUMER), "-B", str(cdir), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         "-DCMAKE_CXX_COMPILER=cl", "-DCMAKE_C_COMPILER=cl",
         f"-DCMAKE_PREFIX_PATH={staging.as_posix()};{prefix_path}", expected_version()], env)
    run([cmake, "--build", str(cdir)], env)
    consumer_env = with_runtime_path(env, [staging, *deps])
    for exe in ("cysigyr_consumer", "cysigyr_consumer_off"):
        out = subprocess.run([str(cdir / f"{exe}.exe")], env=consumer_env, capture_output=True, text=True)
        if out.returncode != 0 or f"{exe}: OK" not in out.stdout:
            raise Failure(f"{exe}: {out.stdout}{out.stderr}")
    return promote(staging, BUILD / name)


def to_wsl_path(path: Path) -> str:
    return subprocess.run(["wsl", "wslpath", "-a", path.resolve().as_posix()], capture_output=True, text=True,
                          check=True).stdout.strip()


def run_linux_script(name: str, label: str, script: str) -> str:
    """Runs a bash script on Linux (in WSL on Windows); returns its output, raises Failure if it fails."""
    BUILD.mkdir(exist_ok=True)
    sh = BUILD / f"prefix-{name}-{label}.sh"
    sh.write_bytes(script.encode("utf-8"))
    log(f"$ bash {sh}")
    cmd = ["wsl", "--", "bash", "-l", to_wsl_path(sh)] if IS_WINDOWS else ["bash", str(sh)]
    res = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    out = (res.stdout + res.stderr).replace("\r", "")
    print(out, flush=True)
    if res.returncode != 0:
        raise Failure("\n".join(out.splitlines()[-30:]))
    return out


def linux_variant(name: str, shared: bool) -> str:
    # The Linux packages are built with the distribution's CMake, Ninja and C++ compiler (WSL on Windows).
    deps = print_prefixes(log, name)
    if IS_WINDOWS and shutil.which("wsl") is None:
        raise Failure("WSL is not available")
    path = to_wsl_path if IS_WINDOWS else (lambda p: p.resolve().as_posix())
    staging, official = path(BUILD / f"{name}.staging"), path(BUILD / name)
    prefix_path = ";".join(path(p) for p in deps)
    work = f"$HOME/cysigyr-prefix/{name}"
    # The staging copy is emptied and promoted from Linux: the .so symbolic links it holds cannot be read from
    # Windows. No LD_LIBRARY_PATH even for the shared packages: each installed library carries a run path.
    out = run_linux_script(name, "build", f"""set -e
rm -rf "{work}" "{staging}"
cmake -S {path(ROOT)} -B {work}/build -G Ninja {' '.join(OPTIONS)} -DCYSIGYR_BUILD_SHARED={'ON' if shared else 'OFF'} \\
    "-DCMAKE_PREFIX_PATH={prefix_path}" >/dev/null
cmake --build {work}/build
ctest --test-dir {work}/build --output-on-failure
cmake --install {work}/build --prefix {staging} >/dev/null
cmake -S {path(CONSUMER)} -B {work}/consumer -G Ninja -DCMAKE_BUILD_TYPE=Release \\
    "-DCMAKE_PREFIX_PATH={staging};{prefix_path}" {expected_version()} >/dev/null
cmake --build {work}/consumer
env -u LD_LIBRARY_PATH {work}/consumer/cysigyr_consumer
env -u LD_LIBRARY_PATH {work}/consumer/cysigyr_consumer_off
""")
    if "cysigyr_consumer: OK" not in out or "cysigyr_consumer_off: OK" not in out:
        raise Failure("\n".join(out.splitlines()[-30:]))
    warnings = [line for line in out.splitlines() if "warning:" in line]
    if warnings:
        raise Failure("warnings:\n" + "\n".join(warnings[:10]))
    # Promotion: cp -a keeps the symbolic links; nothing is deleted from the official prefix, extra files are listed.
    out = run_linux_script(name, "promote", f"""set -e
mkdir -p "{official}"
cp -a "{staging}"/. "{official}"/
echo "PROMOTED $(cd "{staging}" && find . -type f -o -type l | wc -l)"
(cd "{staging}" && find . -type f -o -type l | sort) > {work}/staged.txt
(cd "{official}" && find . -type f -o -type l | sort) > {work}/official.txt
comm -13 {work}/staged.txt {work}/official.txt | sed 's|^[.]/|EXTRA |'
""")
    promoted = next((line.split()[1] for line in out.splitlines() if line.startswith("PROMOTED ")), "?")
    extra = [line[len("EXTRA "):] for line in out.splitlines() if line.startswith("EXTRA ")]
    note = f"; {len(extra)} older file(s) only in the official prefix kept: {', '.join(extra[:5])}" if extra else ""
    return f"{promoted} files installed into {(BUILD / name).relative_to(ROOT)}{note}"


def android_variant() -> str:
    name = ANDROID_VARIANT
    ndk = find_ndk()
    if ndk is None:
        raise Failure("Android NDK not found")
    deps = print_prefixes(log, name)
    env = build_environment()
    cmake = tool("cmake", env)
    staging = fresh(BUILD / f"{name}.staging")
    bdir = BUILD / f"prefix-{name}"
    run([cmake, "-S", str(ROOT), "-B", str(bdir), "-G", "Ninja", *android_args(ndk, deps), *OPTIONS,
         "-DCYSIGYR_BUILD_SHARED=OFF"], env)
    run([cmake, "--build", str(bdir), "--parallel"], env)
    run([cmake, "--install", str(bdir), "--prefix", str(staging)], env)
    cdir = fresh(BUILD / f"consumer-{name}")
    run([cmake, "-S", str(CONSUMER), "-B", str(cdir), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         *android_args(ndk, [staging, *deps]), expected_version()], env)
    run([cmake, "--build", str(cdir)], env)
    if not (cdir / "cysigyr_consumer").exists():
        raise Failure("Android consumer not built")
    return promote(staging, BUILD / name) + f" (NDK {ndk.name}; tests and consumer built, not run)"


VARIANTS = {
    "windows-static": lambda: windows_variant("install", shared=False),
    "windows-shared": lambda: windows_variant("install-shared", shared=True),
    "linux": lambda: linux_variant("install-linux", shared=False),
    "linux-shared": lambda: linux_variant("install-linux-shared", shared=True),
    "android": android_variant,
}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", default="", help="Comma-separated variants: " + ",".join(VARIANTS))
    args = parser.parse_args()
    only = {v for v in args.only.split(",") if v}
    unknown = only - set(VARIANTS)
    if unknown:
        raise SystemExit(f"error: unknown variant(s) {', '.join(sorted(unknown))}")
    results: list[tuple[str, bool, str]] = []
    for name, fn in VARIANTS.items():
        if only and name not in only:
            continue
        log(f"=== {name}")
        try:
            results.append((name, True, fn()))
        except (Failure, subprocess.CalledProcessError, SystemExit) as exc:  # the official prefix stays untouched
            results.append((name, False, f"FAILED (official prefix untouched): {exc}"))
    print("\n" + "=" * 70)
    for name, ok, message in results:
        print(f"  {'OK  ' if ok else 'FAIL'}  {name:<15} {message}")
    print("=" * 70)
    return 0 if all(ok for _, ok, _ in results) else 1


if __name__ == "__main__":
    sys.exit(main())
