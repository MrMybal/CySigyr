#!/usr/bin/env python3
"""Build CySigyr's Cy* dependencies (CySokl, CySkalyr, CyKive) from the latest commit of their checkouts.

CySigyr always validates against the current state of its sibling libraries: no version is pinned.
Each checkout is taken where it is (default: ../CySokl, ../CySkalyr, ../CyKive, or the
CYSOKL_SOURCE_DIR / CYSKALYR_SOURCE_DIR / CYKIVE_SOURCE_DIR environment variables), compiled into
build/deps/ of THIS repository and installed into one prefix: nothing is written into the checkouts.

    python scripts/deps.py                    # host build (cl, Release), prints the prefix
    python scripts/deps.py --compiler clang-cl
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# Dependency order: each library may use the ones before it.
DEPENDENCIES = [
    ("CySokl", "CYSOKL_SOURCE_DIR"),
    ("CySkalyr", "CYSKALYR_SOURCE_DIR"),
    ("CyKive", "CYKIVE_SOURCE_DIR"),
]


def source_dir(lib: str) -> Path:
    env_var = dict(DEPENDENCIES)[lib]
    value = os.environ.get(env_var)
    return (Path(value) if value else ROOT.parent / lib).resolve()


def revision(source: Path) -> str:
    """'<commit> (<describe>)', with ', uncommitted changes' when the working tree is not clean."""
    def git(*args: str) -> str:
        out = subprocess.run(["git", "-C", str(source), *args], capture_output=True, text=True, check=False)
        return out.stdout.strip()

    sha = git("rev-parse", "HEAD") or "unknown"
    describe = git("describe", "--tags", "--always")
    # A Windows checkout seen from WSL (/mnt/<drive>/...) was written with Windows' core.autocrlf and file modes,
    # which Linux git does not know: compare as Windows git would, or every CRLF file looks modified.
    windows_tree = sys.platform.startswith("linux") and str(source.resolve()).startswith("/mnt/")
    status = ["-c", "core.autocrlf=true", "-c", "core.filemode=false"] if windows_tree else []
    dirty = bool(git(*status, "status", "--porcelain"))
    text = f"{sha} ({describe})" if describe and describe != sha[: len(describe)] else sha
    return text + (", uncommitted changes" if dirty else "")


def revisions() -> dict[str, str]:
    return {lib: revision(source_dir(lib)) for lib, _ in DEPENDENCIES}


def print_revisions(log) -> None:
    for lib, rev in revisions().items():
        log(f"dependency {lib:<8} {source_dir(lib)} @ {rev}")


def dependency_args(lib: str) -> list[str]:
    up = lib.upper()
    return [f"-D{up}_BUILD_TESTS=OFF", f"-D{up}_BUILD_EXAMPLES=OFF", f"-D{up}_BUILD_MEASUREMENTS=OFF",
            f"-D{up}_INSTALL=ON", f"-D{up}_TRACE=OFF"]


def build_dependencies(cmake: str, configure_args: list[str], build_root: Path, run,
                       extra_per_lib: dict[str, list[str]] | None = None) -> Path:
    """Configures, builds and installs every dependency into build_root/prefix; returns the prefix.

    `configure_args` carries the generator, compiler / toolchain and build type; `run(cmd)` executes a
    command (it must raise on failure)."""
    prefix = build_root / "prefix"
    if prefix.exists():
        shutil.rmtree(prefix)
    for lib, _ in DEPENDENCIES:
        source = source_dir(lib)
        if not (source / "CMakeLists.txt").exists():
            raise SystemExit(f"error: {lib} sources not found at {source} (set {dict(DEPENDENCIES)[lib]})")
        build_dir = build_root / lib.lower()
        run([cmake, "-S", str(source), "-B", str(build_dir), *configure_args,
             f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}", *dependency_args(lib),
             *((extra_per_lib or {}).get(lib, []))])
        run([cmake, "--build", str(build_dir), "--parallel"])
        run([cmake, "--install", str(build_dir), "--prefix", str(prefix)])
    return prefix


def build_host_dependencies(env: dict[str, str], *, compiler: str = "cl", config: str = "Release") -> Path:
    """Dependencies for the host validation matrix (Visual Studio environment of build.py)."""
    from build import log, run, tool

    cmake = tool("cmake", env)
    c_compiler = {"cl": "cl", "clang-cl": "clang-cl", "g++": "gcc", "clang++": "clang"}.get(compiler, compiler)
    args = ["-G", "Ninja", f"-DCMAKE_BUILD_TYPE={config}", f"-DCMAKE_CXX_COMPILER={compiler}",
            f"-DCMAKE_C_COMPILER={c_compiler}"]
    print_revisions(log)
    return build_dependencies(cmake, args, ROOT / "build" / "deps" / f"host-{compiler}-{config.lower()}",
                              lambda cmd: run(cmd, env))


def main() -> int:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from build import build_environment, log

    parser = argparse.ArgumentParser(description="Build CySigyr's dependencies from their latest commit")
    parser.add_argument("--compiler", default="cl", help="cl, clang-cl, g++, clang++")
    parser.add_argument("--config", default="Release", choices=["Debug", "Release", "RelWithDebInfo"])
    args = parser.parse_args()
    prefix = build_host_dependencies(build_environment(), compiler=args.compiler, config=args.config)
    log(f"dependencies installed in {prefix}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
