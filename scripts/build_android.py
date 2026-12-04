#!/usr/bin/env python3
"""Android ARM64 (arm64-v8a) cross-compilation helper for CySigyr using the Android NDK.

The dependencies come from the official Android prefixes of the sibling checkouts
(<CySokl|CySkalyr|CyKive>/build/install-android-arm64-v8a, scripts/prefixes.py) unless --cysokl-prefix names one
prefix holding them. The NDK is --ndk, ANDROID_NDK_HOME / ANDROID_NDK_ROOT / ANDROID_NDK, or the newest NDK of the
Android SDK (ANDROID_HOME, ANDROID_SDK_ROOT, or the default SDK location).

    python scripts/build_android.py                                   # build with tests (not run: cross-compiled)
    python scripts/build_android.py --install-prefix build/my-prefix
"""

from __future__ import annotations

import argparse
import os
import platform
import sys
from pathlib import Path

from build import ROOT, build_environment, log, run, tool
from deps import DEPENDENCIES

ANDROID_VARIANT = "install-android-arm64-v8a"


def find_ndk() -> Path | None:
    for var in ("ANDROID_NDK_HOME", "ANDROID_NDK_ROOT", "ANDROID_NDK"):
        if os.environ.get(var):
            return Path(os.environ[var])
    default_sdk = (Path(os.environ.get("LOCALAPPDATA", "")) / "Android" / "Sdk" if platform.system() == "Windows"
                   else Path.home() / "Android" / "Sdk")
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT") or default_sdk)
    toolchains = sorted((sdk / "ndk").glob("*/build/cmake/android.toolchain.cmake"),
                        key=lambda p: [int(x) for x in p.parent.parent.parent.name.split(".") if x.isdigit()])
    return toolchains[-1].parent.parent.parent if toolchains else None


def android_args(ndk: Path, prefixes: list[Path], api: str = "android-28") -> list[str]:
    """Toolchain options, and every package found by its <Package>_DIR: the NDK toolchain restricts package
    searches to its sysroot, so CMAKE_PREFIX_PATH alone does not reach the prefixes."""
    toolchain = ndk / "build" / "cmake" / "android.toolchain.cmake"
    if not toolchain.exists():
        raise SystemExit(f"error: Android toolchain file not found at {toolchain}")
    args = [f"-DCMAKE_TOOLCHAIN_FILE={toolchain.as_posix()}", "-DANDROID_ABI=arm64-v8a", f"-DANDROID_PLATFORM={api}",
            f"-DCMAKE_PREFIX_PATH={';'.join(p.as_posix() for p in prefixes)}"]
    for prefix in prefixes:
        for lib in [*(name for name, _ in DEPENDENCIES), "CySigyr"]:
            config_dir = prefix / "lib" / "cmake" / lib
            if (config_dir / f"{lib}Config.cmake").exists():
                args.append(f"-D{lib}_DIR={config_dir.as_posix()}")
    return args


def main() -> int:
    parser = argparse.ArgumentParser(description="Cross-compile CySigyr for Android arm64-v8a")
    parser.add_argument("--ndk", default=None, help="Path to the Android NDK (default: found automatically)")
    parser.add_argument("--cysokl-prefix", default=None,
                        help="One Android prefix holding CySokl, CySkalyr and CyKive (default: the sibling "
                             f"checkouts' build/{ANDROID_VARIANT})")
    parser.add_argument("--build-dir", default="build/android-arm64")
    parser.add_argument("--api", default="android-28")
    parser.add_argument("--shared", action="store_true")
    parser.add_argument("--install-prefix", default=None)
    args = parser.parse_args()

    ndk = Path(args.ndk) if args.ndk else find_ndk()
    if ndk is None:
        raise SystemExit("error: Android NDK not found: pass --ndk or set ANDROID_NDK_HOME")
    if args.cysokl_prefix:
        prefixes = [Path(args.cysokl_prefix).resolve()]
    else:
        from prefixes import print_prefixes

        prefixes = print_prefixes(log, ANDROID_VARIANT)

    env = build_environment()
    cmake = tool("cmake", env)
    build_dir = ROOT / args.build_dir

    run([cmake, "-S", str(ROOT), "-B", str(build_dir), "-G", "Ninja", *android_args(ndk, prefixes, args.api),
         "-DCMAKE_BUILD_TYPE=Release",
         f"-DCYSIGYR_BUILD_SHARED={'ON' if args.shared else 'OFF'}",
         "-DCYSIGYR_BUILD_TESTS=ON",
         "-DCYSIGYR_WITH_CYSKALYR=ON", "-DCYSIGYR_WITH_CYKIVE=ON",
         "-DCYSIGYR_WARNINGS_AS_ERRORS=ON"], env)
    run([cmake, "--build", str(build_dir), "--parallel"], env)
    if args.install_prefix:
        run([cmake, "--install", str(build_dir), "--prefix", str((ROOT / args.install_prefix).resolve())], env)
    log(f"Android arm64-v8a build done (NDK {ndk.name})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
