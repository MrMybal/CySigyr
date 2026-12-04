#!/usr/bin/env python3
"""Portable build helper for CySigyr (configure + build + optional test / install).

Examples:
    python scripts/build.py                                   # Release, tests on, run ctest
    python scripts/build.py --config RelWithDebInfo --compiler clang-cl --asan
    python scripts/build.py --shared                          # shared DLL/.so/.dylib build
    python scripts/build.py --install-prefix build/install    # install CySigyr package
    python scripts/build.py --deps                            # first rebuild CySokl/CySkalyr/CyKive (latest)

Dependencies (CySokl, CySkalyr, CyKive) are taken from the latest commit of their checkouts, never a pinned
version: scripts/deps.py builds them into build/deps/host-<compiler>-<config>/prefix, which is the default prefix
here (CYSOKL_PREFIX or --cysokl-prefix override it).
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# Prefix filled by scripts/deps.py (latest commit of every Cy* dependency).
DEFAULT_CYSOKL_PREFIX = Path(
    os.environ.get("CYSOKL_PREFIX", str(ROOT / "build" / "deps" / "host-cl-release" / "prefix"))
).expanduser().resolve()


def log(message: str) -> None:
    print(f"[cysigyr] {message}", flush=True)


def _vswhere() -> Path | None:
    candidate = (
        Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"))
        / "Microsoft Visual Studio"
        / "Installer"
        / "vswhere.exe"
    )
    return candidate if candidate.exists() else None


def visual_studio_root() -> Path | None:
    vswhere = _vswhere()
    if vswhere is None:
        return None
    out = subprocess.run(
        [
            str(vswhere),
            "-latest",
            "-products",
            "*",
            "-requires",
            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
            "-property",
            "installationPath",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    lines = out.stdout.strip().splitlines()
    return Path(lines[0]) if lines else None


def build_environment() -> dict[str, str]:
    env = dict(os.environ)
    if os.name != "nt" or shutil.which("cl", path=env.get("PATH")):
        return env
    vs = visual_studio_root()
    if vs is None:
        log("warning: Visual Studio not found; relying on current PATH")
        return env
    vcvars = vs / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
    out = subprocess.run(
        f'cmd /s /c ""{vcvars}" >nul && set"',
        capture_output=True,
        text=True,
        shell=True,
        check=True,
    )
    for line in out.stdout.splitlines():
        key, sep, value = line.partition("=")
        if sep:
            env[key] = value
    extra = [
        vs / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin",
        vs / "Common7" / "IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "Ninja",
        vs / "VC" / "Tools" / "Llvm" / "x64" / "bin",
    ]
    path_key = next((k for k in env if k.upper() == "PATH"), "PATH")
    env[path_key] = os.pathsep.join([str(p) for p in extra if p.exists()] + [env.get(path_key, "")])
    return env


def tool(name: str, env: dict[str, str]) -> str:
    path_key = next((k for k in env if k.upper() == "PATH"), "PATH")
    found = shutil.which(name, path=env.get(path_key))
    if not found:
        raise SystemExit(f"error: '{name}' not found")
    return found


def run(cmd: list[str], env: dict[str, str], cwd: Path = ROOT) -> None:
    log("$ " + " ".join(cmd))
    subprocess.run(cmd, cwd=str(cwd), env=env, check=True)


def configure_build(
    build_dir: Path,
    config: str,
    env: dict[str, str],
    *,
    compiler: str | None = None,
    cysokl_prefix: Path | None = None,
    tests: bool = True,
    examples: bool = False,
    measurements: bool = False,
    asan: bool = False,
    werror: bool = True,
    shared: bool = False,
    extra: list[str] | None = None,
) -> None:
    cmake = tool("cmake", env)
    prefix = cysokl_prefix or (DEFAULT_CYSOKL_PREFIX if DEFAULT_CYSOKL_PREFIX.exists() else None)
    cmd = [
        cmake,
        "-S",
        str(ROOT),
        "-B",
        str(build_dir),
        f"-DCMAKE_BUILD_TYPE={config}",
        f"-DCYSIGYR_BUILD_TESTS={'ON' if tests else 'OFF'}",
        f"-DCYSIGYR_BUILD_EXAMPLES={'ON' if examples else 'OFF'}",
        f"-DCYSIGYR_BUILD_MEASUREMENTS={'ON' if measurements else 'OFF'}",
        f"-DCYSIGYR_SANITIZE_ADDRESS={'ON' if asan else 'OFF'}",
        f"-DCYSIGYR_WARNINGS_AS_ERRORS={'ON' if werror else 'OFF'}",
        f"-DCYSIGYR_BUILD_SHARED={'ON' if shared else 'OFF'}",
    ]
    if prefix is not None:
        cmd.append(f"-DCMAKE_PREFIX_PATH={prefix}")
    path_key = next((k for k in env if k.upper() == "PATH"), "PATH")
    if shutil.which("ninja", path=env.get(path_key)):
        cmd += ["-G", "Ninja"]
    if compiler:
        cmd.append(f"-DCMAKE_CXX_COMPILER={compiler}")
        c_comp = {"g++": "gcc", "clang++": "clang", "cl": "cl", "clang-cl": "clang-cl"}.get(compiler, compiler)
        cmd.append(f"-DCMAKE_C_COMPILER={c_comp}")
    cmd += extra or []
    run(cmd, env)
    run([cmake, "--build", str(build_dir), "--config", config, "--parallel"], env)


def run_tests(build_dir: Path, config: str, env: dict[str, str]) -> None:
    run([tool("ctest", env), "--test-dir", str(build_dir), "-C", config, "--output-on-failure"], env)


def install(build_dir: Path, config: str, prefix: Path, env: dict[str, str]) -> None:
    run([tool("cmake", env), "--install", str(build_dir), "--config", config, "--prefix", str(prefix)], env)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build CySigyr")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--config", default="Release", choices=["Debug", "Release", "RelWithDebInfo"])
    parser.add_argument("--compiler", default=None, help="cl, clang-cl, g++, clang++")
    parser.add_argument("--cysokl-prefix", default=None, help="Path to installed CySokl prefix")
    parser.add_argument("--no-tests", action="store_true")
    parser.add_argument("--examples", action="store_true")
    parser.add_argument("--measurements", action="store_true")
    parser.add_argument("--asan", action="store_true")
    parser.add_argument("--no-werror", action="store_true")
    parser.add_argument("--shared", action="store_true")
    parser.add_argument("--install-prefix", default=None)
    parser.add_argument("--cmake-arg", action="append", default=[], help="Extra -D... CMake argument")
    parser.add_argument("--deps", action="store_true",
                        help="Rebuild CySokl, CySkalyr and CyKive from their latest commit first (scripts/deps.py)")
    args = parser.parse_args()

    env = build_environment()
    build_dir = ROOT / (args.build_dir or f"build/{args.config.lower()}")
    cysokl_prefix = Path(args.cysokl_prefix).resolve() if args.cysokl_prefix else None
    if args.deps:
        from deps import build_host_dependencies

        deps_compiler = args.compiler if args.compiler in ("cl", "clang-cl") else "cl"
        cysokl_prefix = build_host_dependencies(env, compiler=deps_compiler)
    configure_build(
        build_dir,
        args.config,
        env,
        compiler=args.compiler,
        cysokl_prefix=cysokl_prefix,
        tests=not args.no_tests,
        examples=args.examples,
        measurements=args.measurements,
        asan=args.asan,
        werror=not args.no_werror,
        shared=args.shared,
        extra=args.cmake_arg,
    )
    if not args.no_tests:
        run_tests(build_dir, args.config, env)
    if args.install_prefix:
        install(build_dir, args.config, (ROOT / args.install_prefix).resolve(), env)
    log("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
