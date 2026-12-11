#!/usr/bin/env python3
"""Cross-build the x86-64 Windows OpenXR release with LLVM-MinGW on PATH."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build/windows/native")
    parser.add_argument("--out", type=Path, default=ROOT / "build/publish")
    parser.add_argument("-D", action="append", default=[], metavar="KEY=VALUE",
                        help="Additional CMake setting, including FetchContent source overrides")
    args = parser.parse_args()
    compiler = shutil.which("x86_64-w64-mingw32-clang")
    if not compiler:
        parser.error("put the bin directory from an LLVM-MinGW UCRT Linux toolchain on PATH")
    toolchain = Path(compiler).absolute().parent.parent
    build = args.build.resolve()
    out = args.out.resolve()
    subprocess.run(["cmake", "-S", ROOT, "-B", build, "-G", "Ninja",
                    f"-DCMAKE_TOOLCHAIN_FILE={ROOT / 'cmake/windows-x64.cmake'}",
                    "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF",
                    *[f"-D{setting}" for setting in args.D]], check=True)
    subprocess.run(["cmake", "--build", build, "--parallel", str(min(12, os.cpu_count() or 1)),
                    "--target", "forzageddon", "forzageddon-server"], check=True)
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out) as directory:
        stage = Path(directory) / "stage"
        subprocess.run(["cmake", "--install", build, "--prefix", stage, "--strip"], check=True)
        executable_dir = stage / "bin"
        for name in ("forzageddon.exe", "forzageddon-server.exe", "SDL2.dll", "openxr_loader.dll"):
            if not (executable_dir / name).is_file():
                raise SystemExit(f"Missing release binary {name}")
        licenses = executable_dir / "licenses"
        shutil.copytree(stage / "share/licenses/forzageddon", licenses)
        shutil.copy2(toolchain / "LICENSE.TXT", licenses / "LLVM.txt")
        runtime = toolchain / "x86_64-w64-mingw32/share/mingw32"
        for name in ("COPYING", "COPYING.MinGW-w64-runtime.txt", "COPYING.MinGW-w64.txt", "COPYING.winpthreads.txt"):
            shutil.copy2(runtime / name, licenses / name)
        shutil.copy2(ROOT / "README.md", executable_dir / "README.md")
        name = "forzageddon-windows-x86_64.zip"
        archive = Path(directory) / name
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=8) as package:
            for path in sorted(executable_dir.rglob("*")):
                if path.is_file():
                    package.write(path, "forzageddon/" + path.relative_to(executable_dir).as_posix())
        with zipfile.ZipFile(archive) as package:
            bad = package.testzip()
            if bad:
                raise SystemExit(f"Release ZIP failed CRC check at {bad}")
        archive.replace(out / name)
    print(out / name)


if __name__ == "__main__":
    main()
