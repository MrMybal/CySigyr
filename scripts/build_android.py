#!/usr/bin/env python3
"""Android ARM64 (arm64-v8a) cross-compilation helper for CySigyr using Android NDK."""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

from build import ROOT, build_environment, log, run, tool


def main() -> int:
    parser = argparse.ArgumentParser(description="Cross-compile CySigyr for Android arm64-v8a")
    parser.add_argument("--ndk", default=os.environ.get("ANDROID_NDK_HOME"), help="Path to Android NDK")
    parser.add_argument("--cysokl-prefix", required=True, help="Path to Android-built CySokl install prefix")
    parser.add_argument("--build-dir", default="build/android-arm64")
    parser.add_argument("--api", default="android-28")
    parser.add_argument("--shared", action="store_true")
    parser.add_argument("--install-prefix", default=None)
    args = parser.parse_args()

    if not args.ndk:
        raise SystemExit("error: set ANDROID_NDK_HOME or pass --ndk")

    toolchain = Path(args.ndk) / "build" / "cmake" / "android.toolchain.cmake"
    if not toolchain.exists():
        raise SystemExit(f"error: Android toolchain file not found at {toolchain}")

    env = build_environment()
    cmake = tool("cmake", env)
    build_dir = ROOT / args.build_dir

    cmd = [
        cmake,
        "-S",
        str(ROOT),
        "-B",
        str(build_dir),
        "-G",
        "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
        "-DANDROID_ABI=arm64-v8a",
        f"-DANDROID_PLATFORM={args.api}",
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_PREFIX_PATH={Path(args.cysokl_prefix).resolve()}",
        f"-DCYSIGYR_BUILD_SHARED={'ON' if args.shared else 'OFF'}",
        "-DCYSIGYR_BUILD_TESTS=ON",
        "-DCYSIGYR_WARNINGS_AS_ERRORS=ON",
    ]
    run(cmd, env)
    run([cmake, "--build", str(build_dir), "--parallel"], env)
    if args.install_prefix:
        run([cmake, "--install", str(build_dir), "--prefix", str((ROOT / args.install_prefix).resolve())], env)
    log("Android arm64-v8a build done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
