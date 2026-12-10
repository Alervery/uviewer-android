"""Fetch pinned Uviewer Android build inputs with Python 3.12+ on Windows.

python android/prepare-deps.py              # libcurl source
python android/prepare-deps.py --sdk --ndk  # also install the verified Windows tools

SDK components go into ANDROID_HOME when set, or %LOCALAPPDATA%/Uviewer-Android-SDK.
Set JAVA_HOME to a JDK 17+ for packaging. CMake uses
<sdk>/ndk/27.2.12479018/build/cmake/android.toolchain.cmake.
"""

from __future__ import annotations

import argparse
import concurrent.futures
from dataclasses import dataclass
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import zipfile


PROJECT = Path(__file__).resolve().parents[1]
GOOGLE = "https://dl.google.com/android/repository/"


@dataclass(frozen=True)
class Package:
    url: str
    digest: str
    target: Path
    marker: str
    algorithm: str = "sha256"


def install(pkg: Package) -> None:
    if (pkg.target / pkg.marker).is_file():
        print(f"Available: {pkg.target}", flush=True)
        return
    if pkg.target.exists():
        raise FileExistsError(f"Incomplete target already exists: {pkg.target}")
    pkg.target.parent.mkdir(parents=True, exist_ok=True)
    parent = pkg.target.parent.resolve()
    with tempfile.TemporaryDirectory(dir=parent, prefix=".uviewer-stage-") as tmp:
        stage = Path(tmp).resolve()
        if stage.parent != parent:
            raise ValueError("Unexpected staging path")
        archive = stage / "package"
        print(f"Downloading {pkg.url}", flush=True)
        curl = shutil.which("curl.exe")
        if not curl:
            raise RuntimeError("Windows curl.exe is required to download Android build dependencies")
        subprocess.run([curl, "--fail", "--location", "--silent", "--show-error",
                        "--proto", "=https", "--proto-redir", "=https",
                        "--retry", "4", "--retry-all-errors", "--connect-timeout", "20",
                        "--speed-limit", "2048", "--speed-time", "45",
                        "--output", str(archive), pkg.url], check=True)
        with archive.open("rb") as data:
            digest = hashlib.file_digest(data, pkg.algorithm).hexdigest()
        if digest != pkg.digest:
            raise ValueError(f"Unexpected {pkg.algorithm} from {pkg.url}")
        tree = stage / "tree"
        tree.mkdir()
        if zipfile.is_zipfile(archive):
            with zipfile.ZipFile(archive) as data:
                if any(not (tree / path).resolve().is_relative_to(tree) for path in data.namelist()):
                    raise ValueError("Invalid archive path")
                data.extractall(tree)
        else:
            with tarfile.open(archive) as data:
                data.extractall(tree, filter="data")
        top = list(tree.iterdir())
        if len(top) != 1 or not (top[0] / pkg.marker).is_file():
            raise ValueError(f"Expected a single package root containing {pkg.marker}")
        top[0].rename(pkg.target)
    print(f"Installed: {pkg.target}", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", action="store_true", help="Install API 35 and build-tools 35.0.0")
    parser.add_argument("--ndk", action="store_true", help="Install the Windows NDK r27c")
    args = parser.parse_args()
    deps = PROJECT / ".android-deps"
    sdk = Path(os.environ.get("ANDROID_HOME") or Path(os.environ["LOCALAPPDATA"]) / "Uviewer-Android-SDK").resolve()
    # Upstream SHA-256: github.com/curl/curl/releases/tag/curl-8_23_0
    packages = [
        Package("https://curl.se/download/curl-8.23.0.tar.xz",
                "8dadd7d2536a314f982ad05a651b713f426bf7d02cc2c76cffb9796f2218e6c5",
                deps / "curl", "CMakeLists.txt"),
    ]
    # SHA-1 values published by Google at dl.google.com/android/repository/repository2-3.xml
    if args.sdk:
        packages.extend([
            Package(GOOGLE + "platform-35_r02.zip", "0bb560a90a7a2cbd0dd8348224d518b638fe7949",
                    sdk / "platforms/android-35", "android.jar", "sha1"),
            Package(GOOGLE + "build-tools_r35_windows.zip", "af059bb67cf7786f45ee0db85e2d24985df1b4b6",
                    sdk / "build-tools/35.0.0", "aapt2.exe", "sha1"),
        ])
    if args.ndk:
        packages.append(Package(GOOGLE + "android-ndk-r27c-windows.zip",
                                "ac5f7762764b1f15341094e148ad4f847d050c38",
                                sdk / "ndk/27.2.12479018", "build/cmake/android.toolchain.cmake", "sha1"))
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as workers:
        list(workers.map(install, packages))


if __name__ == "__main__":
    main()
