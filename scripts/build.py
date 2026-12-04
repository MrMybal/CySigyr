#!/usr/bin/env python3
"""Portable build helper for CySigyr (configure + build + optional test / install).

Examples:
    python scripts/build.py                                   # Release, tests on, run ctest
    python scripts/build.py --config RelWithDebInfo --compiler clang-cl --asan
    python scripts/build.py --shared                          # shared DLL/.so/.dylib build
    python scripts/build.py --install-prefix build/install    # install CySigyr package
    python scripts/build.py --deps                            # rebuild CySokl/CySkalyr/CyKive from source first
    python scripts/build.py --examples --trace --cyinsight-source ../CyInsightLib   # CyInsightLib tracing

The default build has no network access. --trace (CYSIGYR_TRACE) may fetch CyInsightLib 0.1.1 unless a package
(--cyinsight-prefix), a local checkout (--cyinsight-source) or --no-trace-fetch is given.

Dependencies (CySokl, CySkalyr, CyKive), never a pinned version, are found in this order:
  1. --cysokl-prefix / CYSOKL_PREFIX: one prefix holding all three, used as is;
  2. --deps: built from the latest commit of their checkouts by scripts/deps.py into build/deps/;
  3. otherwise the official prefixes of the sibling checkouts (scripts/prefixes.py): build/install[-shared] on
     Windows, build/install-linux[-shared] on Linux, matching --shared. Each must announce its checkout's version;
     CySokl's is required, CySkalyr's and CyKive's are used when present.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))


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
    dependency_prefixes: list[Path] | None = None,
    tests: bool = True,
    examples: bool = False,
    measurements: bool = False,
    asan: bool = False,
    werror: bool = True,
    shared: bool = False,
    trace: bool = False,
    trace_fetch: bool = True,
    cyinsight_source: str | None = None,
    extra: list[str] | None = None,
) -> None:
    cmake = tool("cmake", env)
    if dependency_prefixes is None:
        dependency_prefixes = default_dependency_prefixes(shared)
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
        f"-DCYSIGYR_TRACE={'ON' if trace else 'OFF'}",
        f"-DCYSIGYR_TRACE_FETCH={'ON' if trace_fetch else 'OFF'}",
    ]
    if cyinsight_source:
        cmd.append(f"-DFETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB={Path(cyinsight_source).resolve().as_posix()}")
    cmd.append(f"-DCMAKE_PREFIX_PATH={';'.join(p.as_posix() for p in dependency_prefixes)}")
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


def default_dependency_prefixes(shared: bool) -> list[Path]:
    """CYSOKL_PREFIX when set, else the official prefixes of the sibling checkouts for this host."""
    override = os.environ.get("CYSOKL_PREFIX")
    if override:
        return [Path(override).expanduser().resolve()]
    from prefixes import host_variant, print_prefixes

    # CySkalyr / CyKive are taken when their prefixes exist (CYSIGYR_WITH_CYSKALYR / _CYKIVE need them).
    return print_prefixes(log, host_variant(shared), require_all=False)


def with_runtime_path(env: dict[str, str], prefixes: list[Path]) -> dict[str, str]:
    """A copy of env whose PATH also reaches the DLLs of the given prefixes (Windows shared packages)."""
    bins = [str(p / "bin") for p in prefixes if (p / "bin").is_dir()]
    if not bins:
        return env
    out = dict(env)
    path_key = next((k for k in out if k.upper() == "PATH"), "PATH")
    out[path_key] = os.pathsep.join([*bins, out.get(path_key, "")])
    return out


def run_tests(build_dir: Path, config: str, env: dict[str, str]) -> None:
    run([tool("ctest", env), "--test-dir", str(build_dir), "-C", config, "--output-on-failure"], env)


def install(build_dir: Path, config: str, prefix: Path, env: dict[str, str]) -> None:
    run([tool("cmake", env), "--install", str(build_dir), "--config", config, "--prefix", str(prefix)], env)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build CySigyr")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--config", default="Release", choices=["Debug", "Release", "RelWithDebInfo"])
    parser.add_argument("--compiler", default=None, help="cl, clang-cl, g++, clang++")
    parser.add_argument("--cysokl-prefix", default=None, help="One installed prefix holding CySokl (and CySkalyr, CyKive)")
    parser.add_argument("--no-tests", action="store_true")
    parser.add_argument("--examples", action="store_true")
    parser.add_argument("--measurements", action="store_true")
    parser.add_argument("--asan", action="store_true")
    parser.add_argument("--no-werror", action="store_true")
    parser.add_argument("--shared", action="store_true")
    parser.add_argument("--install-prefix", default=None)
    parser.add_argument("--cmake-arg", action="append", default=[], help="Extra -D... CMake argument")
    parser.add_argument("--trace", action="store_true", help="Enable the optional CyInsightLib tracing (CYSIGYR_TRACE)")
    parser.add_argument("--cyinsight-source", default=None, help="Use a local CyInsightLib checkout with --trace")
    parser.add_argument("--cyinsight-prefix", default=None, help="Use an installed shared CyInsightLib package with --trace")
    parser.add_argument("--no-trace-fetch", action="store_true",
                        help="With --trace, require a supplied CyInsightLib package or target; never fetch")
    parser.add_argument("--deps", action="store_true",
                        help="Rebuild CySokl, CySkalyr and CyKive from their latest commit first (scripts/deps.py)")
    args = parser.parse_args()

    env = build_environment()
    build_dir = ROOT / (args.build_dir or f"build/{args.config.lower()}")
    prefixes = [Path(args.cysokl_prefix).resolve()] if args.cysokl_prefix else None
    if args.deps:
        from deps import build_host_dependencies

        deps_compiler = args.compiler if args.compiler in ("cl", "clang-cl") else "cl"
        prefixes = [build_host_dependencies(env, compiler=deps_compiler)]
    if prefixes is None:
        prefixes = default_dependency_prefixes(args.shared)
    configure_prefixes = list(prefixes)
    if args.cyinsight_prefix:
        configure_prefixes.append(Path(args.cyinsight_prefix).resolve())
    configure_build(
        build_dir,
        args.config,
        env,
        compiler=args.compiler,
        dependency_prefixes=configure_prefixes,
        tests=not args.no_tests,
        examples=args.examples,
        measurements=args.measurements,
        asan=args.asan,
        werror=not args.no_werror,
        shared=args.shared,
        trace=args.trace,
        trace_fetch=not args.no_trace_fetch,
        cyinsight_source=args.cyinsight_source,
        extra=args.cmake_arg,
    )
    if not args.no_tests:
        run_tests(build_dir, args.config, with_runtime_path(env, configure_prefixes))
    if args.install_prefix:
        install(build_dir, args.config, (ROOT / args.install_prefix).resolve(), env)
    log("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())
