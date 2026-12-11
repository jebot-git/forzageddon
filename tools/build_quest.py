#!/usr/bin/env python3
"""Build a signed arm64 Quest NativeActivity APK with a Linux Android SDK."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
AAR_VERSION = "1.1.65"
AAR_HASH = "a298c326085b09181c85235fb04d37510939bd30938ed4322c093c09780e8643"
ARTIFACT = "openxr_loader_for_android"
MAVEN = "https://repo.maven.apache.org/maven2/org/khronos/openxr"


def run(*args, env=None):
    subprocess.run([str(x) for x in args], check=True, env=env)


def installed(directory, required):
    def version(path):
        return tuple(int(part) for part in path.name.removeprefix("android-").split(".") if part.isdigit())
    choices = sorted((p for p in directory.glob("*") if (p / required).exists()), key=version)
    if not choices:
        raise SystemExit(f"Install the Android SDK component providing {directory}/*/{required}")
    return choices[-1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release", action="store_true", help="Package a non-debuggable distribution APK")
    parser.add_argument("--out", type=Path, default=ROOT / "build-quest")
    parser.add_argument("--online-endpoint", default=os.environ.get("FZ_ONLINE_ENDPOINT", ""),
                        help="Package the operator's dedicated service hostname and optional UDP port")
    args = parser.parse_args()
    build = args.out.resolve()
    build.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    if env.get("JAVA_HOME"):
        env["PATH"] = str(Path(env["JAVA_HOME"]) / "bin") + os.pathsep + env["PATH"]
    if not shutil.which("keytool",path=env["PATH"]):
        raise SystemExit("Set JAVA_HOME to a JDK (17 or newer).")
    sdk = Path(env.get("ANDROID_HOME") or env.get("ANDROID_SDK_ROOT") or Path.home() / "Android/Sdk")
    ndk = Path(env["ANDROID_NDK_HOME"]) if env.get("ANDROID_NDK_HOME") else installed(sdk / "ndk", "build/cmake/android.toolchain.cmake")
    bt = installed(sdk / "build-tools", "apksigner")
    platform = installed(sdk / "platforms", "android.jar")
    jar = build / f"{ARTIFACT}-{AAR_VERSION}.aar"
    if not jar.exists() or hashlib.sha256(jar.read_bytes()).hexdigest() != AAR_HASH:
        data = urllib.request.urlopen(f"{MAVEN}/{ARTIFACT}/{AAR_VERSION}/{jar.name}", timeout=60).read()
        if hashlib.sha256(data).hexdigest() != AAR_HASH:
            raise SystemExit("OpenXR loader checksum mismatch")
        jar.write_bytes(data)
    loader = build / "loader"
    with zipfile.ZipFile(jar) as archive:
        for name in archive.namelist():
            if name.startswith(("jni/arm64-v8a/", "prefab/modules/headers/", "META-INF/LICENSE")):
                archive.extract(name,loader)
    native = build / "native"
    run("cmake", "-S", ROOT/"android", "-B", native, "-G", "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={ndk}/build/cmake/android.toolchain.cmake", "-DCMAKE_BUILD_TYPE=Release",
        "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-32", "-DANDROID_STL=c++_static",
        f"-DOPENXR_AAR={loader}", f"-DFZ_ONLINE_ENDPOINT={args.online_endpoint}")
    run("cmake", "--build", native, "--parallel")
    # The activity subclass owns Android USB permissions and the host connection.
    run("cmake", "--install", native, "--prefix", build/"package", "--strip")
    resources = build/"resources.zip"
    run(bt/"aapt2","compile","--dir",ROOT/"android/res","-o",resources)
    unsigned = build/"unsigned.apk"
    manifest = ROOT/"android/AndroidManifest.xml"
    if args.release:
        android = "http://schemas.android.com/apk/res/android"
        ET.register_namespace("android", android)
        tree = ET.parse(manifest)
        tree.getroot().find("application").set(f"{{{android}}}debuggable", "false")
        manifest = build/"distribution-manifest.xml"
        tree.write(manifest, encoding="utf-8", xml_declaration=True)
    run(bt/"aapt2", "link", "-o", unsigned, "-I", platform/"android.jar", "--manifest",
        manifest, "-0", "mop", "-A", ROOT/"assets", resources)
    with tempfile.TemporaryDirectory(dir=build) as temp:
        classes = Path(temp)/"classes"
        classes.mkdir()
        sources = sorted((ROOT/"android/java").rglob("*.java"))
        run("javac", "--release", "8", "-classpath", platform/"android.jar", "-d", classes, *sources, env=env)
        run(bt/"d8", "--release", "--min-api", "32", "--lib", platform/"android.jar",
            "--output", temp, *sorted(classes.rglob("*.class")), env=env)
        with zipfile.ZipFile(unsigned, "a") as apk:
            apk.write(Path(temp)/"classes.dex", "classes.dex", zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(unsigned,"a") as apk:
        # Native XR64 opens real files. Cache the extracted models on the headset
        # and refresh them when a new build changes their contents.
        apk.write(ROOT/"data/region/ODbL-1.0.txt", "assets/licenses/ODbL-1.0.txt", zipfile.ZIP_DEFLATED)
        apk.write(ROOT/"src/region_data.inc", "assets/map-source/region_data.inc", zipfile.ZIP_DEFLATED)
        asset_root=ROOT/"assets"
        game_files=sorted([*asset_root.glob("*.md3"),*(asset_root/"type").glob("*.fzm"),
                           asset_root/"terrain/dyfi.rtin",asset_root/"traffic/fleet.bin", *(asset_root/"audio").glob("*.pcm"),*(asset_root/"radio").glob("*.mop")])
        listing=[]
        revision=hashlib.sha256()
        for asset in game_files:
            data=asset.read_bytes()
            name=asset.relative_to(asset_root).as_posix()
            listing.append(f"{len(data)} {name}\n")
            revision.update(name.encode()+b"\0"+hashlib.sha256(data).digest())
        apk.writestr("assets/runtime-files.txt",revision.hexdigest()+"\n"+"".join(listing))
        apk.write(build/"package/libforzageddon.so","lib/arm64-v8a/libforzageddon.so",zipfile.ZIP_STORED)
        loader_name = "jni/arm64-v8a/libopenxr_loader.so"
        apk.write(loader/loader_name,loader_name.replace("jni/","lib/"),zipfile.ZIP_STORED)
        apk.write(loader/"META-INF/LICENSE","assets/licenses/khronos-loader.txt")
    aligned = build/"aligned.apk"
    run(bt/"zipalign","-P","16","-f","4",unsigned,aligned)
    # Use the normal SDK debug identity so incremental sideloads preserve app data.
    key = Path.home()/".android/debug.keystore"
    if not key.exists():
        key.parent.mkdir(parents=True,exist_ok=True)
        run("keytool","-genkeypair","-keystore", key,"-storepass","android","-keypass","android",
            "-alias","androiddebugkey","-keyalg","RSA","-keysize","2048","-validity","10000",
            "-dname","CN=Android Debug,O=Android,C=US",env=env)
    final = build/"forzageddon-quest3.apk"
    run(bt/"apksigner","sign","--ks",key,"--ks-key-alias","androiddebugkey",
        "--min-sdk-version","24","--v2-signing-enabled","true","--v3-signing-enabled","true",
        "--ks-pass","pass:android","--key-pass","pass:android","--out",final,aligned,env=env)
    run(bt/"apksigner","verify","--min-sdk-version","24","--verbose",final,env=env)
    run(bt/"zipalign","-c","-P","16","4",final)
    print(final)


if __name__ == "__main__":
    main()
