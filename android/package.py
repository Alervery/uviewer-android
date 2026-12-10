"""Package the Android frontend and the compiled Uviewer C++ client, locally."""
import argparse
import configparser
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parent.parent
ANDROID = ROOT / "android"


def run(args, env):
    subprocess.run([str(value) for value in args], check=True, env=env)


def display_preferences(path):
    # Copy display choices only. A Switch profile may also hold device-specific settings.
    cfg = configparser.ConfigParser(interpolation=None, strict=False)
    cfg.read_string("[uviewer]\n" + path.read_text(encoding="utf-8-sig"))
    values = cfg["uviewer"]
    ranges = {"width": (320, 1920), "height": (180, 1080), "fps": (30, 60),
              "quality": (1, 6), "max_bitrate_mbps": (0, 100), "playout_delay_ms": (0, 100)}
    output = []
    for key, (lo, hi) in ranges.items():
        if key in values:
            val = int(values[key])
            if not lo <= val <= hi:
                raise ValueError(f"Unsupported display preference: {key}")
            output.append(f"{key}={val}")
    if values.get("video_codec") in ("h264", "hevc"):
        output.append("video_codec=" + values["video_codec"])
    return "\n".join(output) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sdk", type=Path, default=os.getenv("ANDROID_HOME"))
    parser.add_argument("--jdk", type=Path, default=os.getenv("JAVA_HOME"))
    parser.add_argument("--lib", type=Path, default=ROOT / ".android-build/x86_64/libuviewer.so")
    parser.add_argument("--output", type=Path, default=ROOT / "dist/uviewer-android-v0.1.0-x86_64.apk")
    parser.add_argument("--preferences", type=Path, help="Seed compatible display settings from a Switch config.ini")
    args = parser.parse_args()
    if not args.sdk or not args.jdk:
        parser.error("Set ANDROID_HOME and JAVA_HOME or pass --sdk and --jdk.")
    so = args.lib.resolve(strict=True)
    with so.open("rb") as library:
        header = library.read(20)
    if len(header) < 20 or header[:6] != b"\x7fELF\x02\x01" or int.from_bytes(header[18:20], "little") != 62:
        parser.error("--lib must be an x86_64 ELF shared library")
    env = os.environ.copy()
    env["JAVA_HOME"] = str(args.jdk)
    env["PATH"] = str(args.jdk / "bin") + os.pathsep + env["PATH"]
    tools = args.sdk / "build-tools/35.0.0"
    android_jar = args.sdk / "platforms/android-35/android.jar"
    suffix = ".exe" if os.name == "nt" else ""
    jbin = lambda name: args.jdk / "bin" / (name + suffix)
    sdkbin = lambda name: tools / (name + suffix)
    work_root = ROOT / ".android-build"
    work_root.mkdir(exist_ok=True)
    key_dir = Path(os.getenv("UVIEWER_SIGNING_DIR") or (Path(os.getenv("LOCALAPPDATA") or Path.home() / ".local/share") / "Uviewer-Public/signing"))
    key_dir.mkdir(parents=True, exist_ok=True)
    key = key_dir / "local-development.p12"
    if not key.is_file():
        run([jbin("keytool"), "-genkeypair", "-alias", "uviewer", "-keystore", key,
             "-storetype", "PKCS12", "-storepass", "android", "-keyalg", "RSA",
             "-keysize", "3072", "-validity", "10000", "-dname", "CN=Uviewer local development"], env)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="apk-", dir=work_root) as job:
        temp = Path(job).resolve()
        assert temp.parent == work_root.resolve() and temp.name.startswith("apk-")
        classes = temp / "classes"
        dex = temp / "dex"
        classes.mkdir()
        dex.mkdir()
        run([jbin("javac"), "--release", "8", "-encoding", "UTF-8", "-classpath", android_jar,
             "-d", classes, *sorted((ANDROID / "src").rglob("*.java"))], env)
        run([jbin("jar"), "cf", temp / "classes.jar", "-C", classes, "."], env)
        run([jbin("java"), "-cp", tools / "lib/d8.jar", "com.android.tools.r8.D8",
             "--min-api", "28", "--lib", android_jar, "--output", dex, temp / "classes.jar"], env)
        run([sdkbin("aapt2"), "compile", "--dir", ANDROID / "res", "-o", temp / "res.zip"], env)
        base = temp / "resources.apk"
        run([sdkbin("aapt2"), "link", "-I", android_jar, "--manifest", ANDROID / "AndroidManifest.xml",
             "-o", base, temp / "res.zip"], env)
        with zipfile.ZipFile(base, "a") as apk:
            apk.write(dex / "classes.dex", "classes.dex", compress_type=zipfile.ZIP_DEFLATED)
            apk.write(so, "lib/x86_64/libuviewer.so", compress_type=zipfile.ZIP_DEFLATED)
            if args.preferences:
                apk.writestr("assets/initial-display.ini", display_preferences(args.preferences))
            for f in ["LICENSE", "NOTICE.md", "THIRD_PARTY.md"]:
                apk.write(ROOT / f, "assets/licenses/" + f)
            for f in sorted((ROOT / "licenses").glob("*")):
                if f.is_file():
                    apk.write(f, "assets/licenses/" + f.name)
        aligned = temp / "aligned.apk"
        out = temp / "signed.apk"
        run([sdkbin("zipalign"), "-f", "4", base, aligned], env)
        signer = [jbin("java"), "-jar", tools / "lib/apksigner.jar"]
        run([*signer, "sign", "--ks", key, "--ks-key-alias", "uviewer", "--ks-pass", "pass:android",
             "--out", out, aligned], env)
        run([*signer, "verify", "--verbose", out], env)
        shutil.copyfile(out, args.output)
    print(f"APK: {args.output.resolve()}")


if __name__ == "__main__":
    main()
