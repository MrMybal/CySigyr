#!/usr/bin/env python3
"""Full CySigyr validation matrix (static, shared DLL, clang-cl ASan/UBSan, compile-out OFF,
binary sentinel audit, measurements benchmark, install & downstream find_package smoke test).

The Cy* dependencies (CySokl, CySkalyr, CyKive) are first rebuilt from the latest commit of their checkouts
(scripts/deps.py; --reuse-deps keeps an existing build/deps prefix). Their revisions are printed.
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from build import ROOT, build_environment, configure_build, install, log, run, run_tests, tool
from deps import ROOT as _DEPS_ROOT, build_host_dependencies, print_revisions

assert _DEPS_ROOT == ROOT

# Both optional integrations are switched on: the suites must pass with them (Cyngine handoff).
WITH_OPTIONAL_DEPS = ["-DCYSIGYR_WITH_CYSKALYR=ON", "-DCYSIGYR_WITH_CYKIVE=ON"]


def audit_binary_excludes(exe_path: Path, forbidden: list[bytes]) -> None:
    data = exe_path.read_bytes()
    for token in forbidden:
        if token in data:
            raise SystemExit(f"error: forbidden stripped literal {token!r} found in {exe_path}")
    log(f"binary sentinel audit PASS: {exe_path.name} excludes {len(forbidden)} stripped literals")


def verify_consumer_find_package(prefix: Path, deps_prefix: Path, env: dict[str, str], label: str) -> None:
    cmake = tool("cmake", env)
    cysokl_prefix = deps_prefix
    with tempfile.TemporaryDirectory(prefix=f"cysigyr_consumer_{label}_") as tmp:
        src = Path(tmp) / "src"
        bld = Path(tmp) / "bld"
        src.mkdir()
        (src / "CMakeLists.txt").write_text(
            """cmake_minimum_required(VERSION 3.24)
project(CySigyrConsumerSmoke LANGUAGES C CXX)
find_package(CySigyr CONFIG REQUIRED)

add_executable(consumer_full main.cpp)
target_link_libraries(consumer_full PRIVATE CySigyr::CySigyr)

add_executable(consumer_off main_off.cpp)
target_compile_definitions(consumer_off PRIVATE CYSIGYR_ENABLED=0)
target_link_libraries(consumer_off PRIVATE CySigyr::Headers)
""",
            encoding="utf-8",
        )
        (src / "main.cpp").write_text(
            """#include <cysigyr/CySigyr.h>
#include <cysigyr/c_api/cysigyr_c.h>
struct SmokeComp { float v = 42.0f; };
CYSIGYR_REFLECT(SmokeComp, "smoke.Comp") {
    type.field<&SmokeComp::v>("v", 1);
}
int main() {
    if (cysigyr_global_registry() != nullptr) {
        return 2; // the library must not create a registry by itself
    }
    cysigyr::GlobalRegistryScope scope; // host-owned global registry + static declarations
    auto& reg = cysigyr::TypeRegistry::global();
    SmokeComp c{};
    auto r = reg.getField(cysigyr::AnyView::from(c), "v");
    return (r.ok() && r.value().tryGet<float>() == 42.0f && cysigyr_global_registry() != nullptr) ? 0 : 1;
}
""",
            encoding="utf-8",
        )
        (src / "main_off.cpp").write_text(
            """#include <cysigyr/Macros.h>
struct OffComp { int x = 7; };
CYSIGYR_REFLECT(OffComp, "smoke.Off") { type.field<&OffComp::x>("x", 1); }
int main() { OffComp c{}; return c.x == 7 ? 0 : 1; }
""",
            encoding="utf-8",
        )
        prefix_list = f"{prefix};{cysokl_prefix}" if cysokl_prefix.exists() else str(prefix)
        cmd = [cmake, "-S", str(src), "-B", str(bld), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
               f"-DCMAKE_PREFIX_PATH={prefix_list}"]
        run(cmd, env, cwd=src)
        run([cmake, "--build", str(bld), "--parallel"], env, cwd=src)

        run_env = dict(env)
        bin_dir = prefix / "bin"
        if bin_dir.exists():
            path_key = next((k for k in run_env if k.upper() == "PATH"), "PATH")
            run_env[path_key] = str(bin_dir) + ";" + run_env.get(path_key, "")
        exe_ext = ".exe" if sys.platform.startswith("win") else ""
        run([str(bld / f"consumer_full{exe_ext}")], run_env, cwd=bld)
        run([str(bld / f"consumer_off{exe_ext}")], run_env, cwd=bld)
        log(f"consumer find_package(CySigyr) PASS ({label})")


def main() -> int:
    parser = argparse.ArgumentParser(description="CySigyr validation matrix")
    parser.add_argument("--reuse-deps", action="store_true",
                        help="Keep the existing build/deps prefix instead of rebuilding the latest dependencies")
    args = parser.parse_args()

    env = build_environment()
    exe_ext = ".exe" if sys.platform.startswith("win") else ""

    # 0. Dependencies: latest commit of CySokl, CySkalyr, CyKive (no pinned version).
    deps_prefix = ROOT / "build" / "deps" / "host-cl-release" / "prefix"
    if args.reuse_deps and deps_prefix.exists():
        print_revisions(log)
    else:
        deps_prefix = build_host_dependencies(env, compiler="cl", config="Release")

    # 1. MSVC Release Static + Tests + Examples + Measurements + Install
    static_dir = ROOT / "build" / "validate-msvc-static"
    install_static = ROOT / "build" / "install"
    configure_build(static_dir, "Release", env, compiler="cl", cysokl_prefix=deps_prefix, tests=True,
                    examples=True, measurements=True, werror=True, shared=False, extra=WITH_OPTIONAL_DEPS)
    run_tests(static_dir, "Release", env)
    run([str(static_dir / f"cysigyr_measurements{exe_ext}")], env, cwd=static_dir)

    # Binary sentinel audit proving zero metadata strings survive compile-out/stripping
    audit_binary_excludes(
        static_dir / f"cysigyr_compile_out_off_test{exe_ext}",
        [b"game.OffHealthComponent", b"ShouldNotExist", b"TooltipShouldNotExist", b"takeDamage"],
    )
    audit_binary_excludes(
        static_dir / f"cysigyr_stripped_modes_test{exe_ext}",
        [b"STRIPPED_FIELD_TOOLTIP_SENTINEL", b"STRIPPED_TYPE_TOOLTIP", b"STRIPPED_CAT", b"applySecret"],
    )

    if install_static.exists():
        shutil.rmtree(install_static)
    install(static_dir, "Release", install_static, env)
    verify_consumer_find_package(install_static, deps_prefix, env, "static")

    # 2. MSVC Release Shared (DLL) + SharedRegistryAcrossDlls + Install
    shared_dir = ROOT / "build" / "validate-msvc-shared"
    install_shared = ROOT / "build" / "install-shared"
    configure_build(shared_dir, "Release", env, compiler="cl", cysokl_prefix=deps_prefix, tests=True,
                    examples=True, measurements=False, werror=True, shared=True, extra=WITH_OPTIONAL_DEPS)
    run_tests(shared_dir, "Release", env)
    if install_shared.exists():
        shutil.rmtree(install_shared)
    install(shared_dir, "Release", install_shared, env)
    verify_consumer_find_package(install_shared, deps_prefix, env, "shared")

    # 3. clang-cl RelWithDebInfo + ASan/UBSan
    asan_dir = ROOT / "build" / "validate-clangcl-asan"
    configure_build(asan_dir, "RelWithDebInfo", env, compiler="clang-cl", cysokl_prefix=deps_prefix, tests=True,
                    examples=True, measurements=False, asan=True, werror=True, shared=False)
    run_tests(asan_dir, "RelWithDebInfo", env)

    # 4. Project-wide CYSIGYR_ENABLED=OFF build
    off_dir = ROOT / "build" / "validate-compile-out-off"
    configure_build(off_dir, "Release", env, compiler="cl", cysokl_prefix=deps_prefix, tests=True,
                    examples=True, measurements=False, werror=True, shared=False, extra=["-DCYSIGYR_ENABLED=OFF"])
    run_tests(off_dir, "Release", env)

    log("ALL VALIDATION MATRIX CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
