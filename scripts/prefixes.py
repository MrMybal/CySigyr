#!/usr/bin/env python3
"""The official install prefixes of CySigyr's Cy* dependencies (CySokl, CySkalyr, CyKive).

Each sibling checkout publishes its packages under build/ (its own install scripts keep them current):

  build/install                      Windows, static
  build/install-shared               Windows, DLLs
  build/install-linux                Linux (WSL on Windows), static
  build/install-linux-shared         Linux, shared objects
  build/install-android-arm64-v8a    Android arm64-v8a (NDK)

CySigyr builds against the prefixes of the same name (build.py, validate.py, install_prefixes.py) and publishes its
own prefixes under the same names. The checkouts are found where deps.py finds them (../CySokl, ../CySkalyr,
../CyKive, or CYSOKL_SOURCE_DIR / CYSKALYR_SOURCE_DIR / CYKIVE_SOURCE_DIR). Nothing here writes into a checkout.

    python scripts/prefixes.py                  # lists the prefixes, their versions and the checkout revisions
"""

from __future__ import annotations

import platform
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from deps import DEPENDENCIES, revision, source_dir  # noqa: E402

VARIANTS = ["install", "install-shared", "install-linux", "install-linux-shared", "install-android-arm64-v8a"]


def host_variant(shared: bool = False) -> str:
    """The prefix name of this host: install[-shared] on Windows, install-linux[-shared] on Linux."""
    base = "install" if platform.system() == "Windows" else "install-linux"
    return f"{base}-shared" if shared else base


def sibling_prefix(lib: str, variant: str) -> Path:
    return source_dir(lib) / "build" / variant


def package_version(prefix: Path, lib: str) -> str | None:
    config = prefix / "lib" / "cmake" / lib / f"{lib}ConfigVersion.cmake"
    if not config.exists():
        return None
    found = re.search(r'set\(PACKAGE_VERSION "([^"]+)"\)', config.read_text(encoding="utf-8", errors="replace"))
    return found.group(1) if found else None


def checkout_version(lib: str) -> str | None:
    return version_of_checkout(source_dir(lib))


def version_of_checkout(root: Path) -> str | None:
    """The project version a checkout's CMakeLists.txt declares (literal, or read from its version header)."""
    cmake = root / "CMakeLists.txt"
    if not cmake.exists():
        return None
    text = cmake.read_text(encoding="utf-8", errors="replace")
    found = re.search(r"project\(\s*\w+[^)]*?VERSION\s+([0-9.]+)", text)
    if found:
        return found.group(1)
    # Version read by CMake from a header ("single source of truth": #define <LIB>_VERSION_MAJOR 0 ...).
    header = re.search(r'file\(STRINGS\s+"\$\{CMAKE_CURRENT_SOURCE_DIR\}/([^"]+)"', text)
    if not header or not (root / header.group(1)).exists():
        return None
    parts = dict(re.findall(r"^#define \w+_VERSION_(MAJOR|MINOR|PATCH) ([0-9]+)$",
                            (root / header.group(1)).read_text(encoding="utf-8", errors="replace"),
                            re.MULTILINE))
    return ".".join(parts[k] for k in ("MAJOR", "MINOR", "PATCH")) if len(parts) == 3 else None


def sibling_prefixes(variant: str, require_all: bool = True) -> list[Path]:
    """The prefixes of `variant`, most dependent first (CyKive, CySkalyr, CySokl). Exits if one announces another
    version than its checkout (a prefix not refreshed after a release), or if one is missing: CySokl always, the
    optional CySkalyr / CyKive only with `require_all` (they are needed by CYSIGYR_WITH_CYSKALYR / _CYKIVE only)."""
    prefixes = []
    for lib, _ in reversed(DEPENDENCIES):
        prefix = sibling_prefix(lib, variant)
        installed = package_version(prefix, lib)
        if installed is None:
            if require_all or lib == "CySokl":
                raise SystemExit(f"error: {prefix} holds no {lib} package: install the {lib} prefixes first")
            continue
        expected = checkout_version(lib)
        if expected is not None and installed != expected:
            raise SystemExit(f"error: {prefix} holds {lib} {installed} but the checkout is {expected}: "
                             f"refresh the {lib} prefixes first")
        prefixes.append(prefix)
    return prefixes


def prefix_path(prefixes: list[Path]) -> str:
    """A CMAKE_PREFIX_PATH value."""
    return ";".join(p.as_posix() for p in prefixes)


def print_prefixes(log, variant: str, require_all: bool = True) -> list[Path]:
    prefixes = sibling_prefixes(variant, require_all)
    for prefix in prefixes:
        lib = next(name for name, _ in DEPENDENCIES if sibling_prefix(name, variant) == prefix)
        log(f"dependency {lib:<8} {prefix} ({lib} {package_version(prefix, lib)}), "
            f"checkout @ {revision(source_dir(lib))}")
    return prefixes


def main() -> int:
    for variant in VARIANTS:
        print(f"== {variant}")
        for lib, _ in reversed(DEPENDENCIES):
            prefix = sibling_prefix(lib, variant)
            print(f"  {lib:<8} {package_version(prefix, lib) or 'missing':<8} {prefix}")
    for lib, _ in DEPENDENCIES:
        print(f"{lib:<8} checkout {checkout_version(lib)} @ {revision(source_dir(lib))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
