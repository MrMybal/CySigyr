#!/usr/bin/env python3
"""Full CySigyr validation matrix (static, shared DLL, clang-cl ASan/UBSan, compile-out OFF,
binary sentinel audit, measurements benchmark, install & downstream find_package smoke test).

The Cy* dependencies (CySokl, CySkalyr, CyKive) are taken from the official prefixes of their checkouts
(build/install for the static configurations, build/install-shared for the DLL one; scripts/prefixes.py), which
must announce their checkout's version. --deps-from-source rebuilds them from the latest commit instead
(scripts/deps.py; add --reuse-deps to keep an existing build/deps prefix). Versions and revisions are printed.

--cyinsight-source <CyInsightLib 0.1.1 checkout> adds an instrumented configuration (CYSIGYR_TRACE=ON): tests, the
capture example that checks its own trace, and an installed package consumed with find_package. Without it the
matrix has no network access and needs no SDK.

The packages installed here go to build/validate-install-*: CySigyr's official prefixes (build/install...) are
published by scripts/install_prefixes.py only.
"""

from __future__ import annotations

import argparse
import shutil
import sys
import tempfile
from pathlib import Path

from build import ROOT, build_environment, configure_build, install, log, run, run_tests, tool, with_runtime_path
from deps import ROOT as _DEPS_ROOT, build_host_dependencies, print_revisions
from prefixes import print_prefixes, version_of_checkout

assert _DEPS_ROOT == ROOT

CONSUMER = ROOT / "tests" / "consumer"

# Both optional integrations are switched on: the suites must pass with them (Cyngine handoff).
WITH_OPTIONAL_DEPS = ["-DCYSIGYR_WITH_CYSKALYR=ON", "-DCYSIGYR_WITH_CYKIVE=ON"]


def audit_binary_excludes(exe_path: Path, forbidden: list[bytes]) -> None:
    data = exe_path.read_bytes()
    for token in forbidden:
        if token in data:
            raise SystemExit(f"error: forbidden stripped literal {token!r} found in {exe_path}")
    log(f"binary sentinel audit PASS: {exe_path.name} excludes {len(forbidden)} stripped literals")


def verify_consumer_find_package(prefix: Path, dependency_prefixes: list[Path], env: dict[str, str],
                                 label: str) -> None:
    """Configures tests/consumer against the installed package (warnings as errors) and runs both programs."""
    cmake = tool("cmake", env)
    with tempfile.TemporaryDirectory(prefix=f"cysigyr_consumer_{label}_") as tmp:
        bld = Path(tmp) / "bld"
        prefix_path = ";".join(p.as_posix() for p in [prefix, *dependency_prefixes])
        run([cmake, "-S", str(CONSUMER), "-B", str(bld), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
             f"-DCMAKE_PREFIX_PATH={prefix_path}", f"-DCYSIGYR_EXPECTED_VERSION={version_of_checkout(ROOT)}"], env)
        run([cmake, "--build", str(bld), "--parallel"], env)
        run_env = with_runtime_path(env, [prefix, *dependency_prefixes])
        exe_ext = ".exe" if sys.platform.startswith("win") else ""
        run([str(bld / f"cysigyr_consumer{exe_ext}")], run_env, cwd=bld)
        run([str(bld / f"cysigyr_consumer_off{exe_ext}")], run_env, cwd=bld)
        log(f"consumer find_package(CySigyr) PASS ({label})")


def main() -> int:
    parser = argparse.ArgumentParser(description="CySigyr validation matrix")
    parser.add_argument("--deps-from-source", action="store_true",
                        help="Rebuild CySokl, CySkalyr and CyKive from their latest commit (build/deps) instead of "
                             "using their official prefixes")
    parser.add_argument("--reuse-deps", action="store_true",
                        help="With --deps-from-source: keep an existing build/deps prefix")
    parser.add_argument("--cyinsight-source", default=None,
                        help="Local CyInsightLib 0.1.1 checkout: also validate the CYSIGYR_TRACE=ON configuration")
    args = parser.parse_args()

    env = build_environment()
    exe_ext = ".exe" if sys.platform.startswith("win") else ""

    # 0. Dependencies: CySokl, CySkalyr, CyKive at their current version (no pinned version).
    if args.deps_from_source:
        deps_prefix = ROOT / "build" / "deps" / "host-cl-release" / "prefix"
        if args.reuse_deps and deps_prefix.exists():
            print_revisions(log)
        else:
            deps_prefix = build_host_dependencies(env, compiler="cl", config="Release")
        static_deps = shared_deps = [deps_prefix]
    else:
        static_deps = print_prefixes(log, "install")
        shared_deps = print_prefixes(log, "install-shared")

    # 1. MSVC Release Static + Tests + Examples + Measurements + Install
    static_dir = ROOT / "build" / "validate-msvc-static"
    install_static = ROOT / "build" / "validate-install-static"
    configure_build(static_dir, "Release", env, compiler="cl", dependency_prefixes=static_deps, tests=True,
                    examples=True, measurements=True, werror=True, shared=False, extra=WITH_OPTIONAL_DEPS)
    run_tests(static_dir, "Release", env)
    run([str(static_dir / f"cysigyr_measurements{exe_ext}")], env, cwd=static_dir)

    # Binary sentinel audit proving zero metadata strings survive compile-out/stripping
    audit_binary_excludes(
        static_dir / f"cysigyr_compile_out_off_test{exe_ext}",
        [b"game.OffHealthComponent", b"ShouldNotExist", b"TooltipShouldNotExist", b"takeDamage",
         b"OffScriptNameSentinel", b"OffScriptFieldSentinel"],
    )
    audit_binary_excludes(
        static_dir / f"cysigyr_stripped_modes_test{exe_ext}",
        [b"STRIPPED_FIELD_TOOLTIP_SENTINEL", b"STRIPPED_TYPE_TOOLTIP", b"STRIPPED_CAT", b"applySecret",
         b"STRIPPED_SCRIPT_NAME_SENTINEL", b"STRIPPED_SCRIPT_DEPRECATION_SENTINEL"],
    )

    if install_static.exists():
        shutil.rmtree(install_static)
    install(static_dir, "Release", install_static, env)
    verify_consumer_find_package(install_static, static_deps, env, "static")

    # 2. MSVC Release Shared (DLL) + SharedRegistryAcrossDlls + Install
    shared_dir = ROOT / "build" / "validate-msvc-shared"
    install_shared = ROOT / "build" / "validate-install-shared"
    configure_build(shared_dir, "Release", env, compiler="cl", dependency_prefixes=shared_deps, tests=True,
                    examples=True, measurements=False, werror=True, shared=True, extra=WITH_OPTIONAL_DEPS)
    run_tests(shared_dir, "Release", with_runtime_path(env, shared_deps))
    if install_shared.exists():
        shutil.rmtree(install_shared)
    install(shared_dir, "Release", install_shared, env)
    verify_consumer_find_package(install_shared, shared_deps, env, "shared")

    # 3. clang-cl RelWithDebInfo + ASan/UBSan
    asan_dir = ROOT / "build" / "validate-clangcl-asan"
    configure_build(asan_dir, "RelWithDebInfo", env, compiler="clang-cl", dependency_prefixes=static_deps, tests=True,
                    examples=True, measurements=False, asan=True, werror=True, shared=False)
    run_tests(asan_dir, "RelWithDebInfo", env)

    # 4. Project-wide CYSIGYR_ENABLED=OFF build
    off_dir = ROOT / "build" / "validate-compile-out-off"
    configure_build(off_dir, "Release", env, compiler="cl", dependency_prefixes=static_deps, tests=True,
                    examples=True, measurements=False, werror=True, shared=False, extra=["-DCYSIGYR_ENABLED=OFF"])
    run_tests(off_dir, "Release", env)

    # 5. Optional: CYSIGYR_TRACE=ON against a local CyInsightLib checkout (never fetched here)
    if args.cyinsight_source:
        trace_dir = ROOT / "build" / "validate-msvc-trace"
        install_trace = ROOT / "build" / "validate-install-trace"
        configure_build(trace_dir, "Release", env, compiler="cl", dependency_prefixes=static_deps, tests=True,
                        examples=True, measurements=False, werror=True, shared=False, trace=True,
                        cyinsight_source=args.cyinsight_source)
        run_tests(trace_dir, "Release", env)
        if install_trace.exists():
            shutil.rmtree(install_trace)
        install(trace_dir, "Release", install_trace, env)
        verify_consumer_find_package(install_trace, static_deps, env, "trace")

    log("ALL VALIDATION MATRIX CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
