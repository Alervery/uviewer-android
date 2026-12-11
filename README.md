[English](README.md) | [简体中文](README.zh-CN.md)

<div align="center">

<img src="./docs/images/app-icon.svg" width="100" alt="Uviewer Android icon" />

# Uviewer Android

</div>

An **unofficial Android x86_64 client adaptation** of [doke69/YOUYOU-Remote-ns](https://github.com/doke69/YOUYOU-Remote-ns). It reuses upstream C++ account, signaling, WebRTC, and control channels, connecting them to keyboard/mouse input, Surface, MediaCodec, and AAudio in a native Android Activity.

This release targets **x86_64 environments running Android 9+**, mainly compatible environments such as BlueStacks Pie64. It is not an ARM phone APK. The project does not claim the upstream Switch client as work created from scratch, and does not distribute the official controlled-side application or client authentication materials.

## Download and first use

1. Download `uviewer-android-v0.1.0-x86_64.apk` from [Releases](https://github.com/Alervery/uviewer-android/releases/latest). Check its SHA-256 against `SHA256SUMS`, then install it in an Android 9+ x86_64 environment.
2. Open Uviewer. Without a connection configuration, the home screen asks you to **Import connection configuration** (`导入连接配置`). Obtain a compatible configuration that you are **authorized to use**, then import it through Android's file picker. The current format check requires 24 bytes. This project does not supply, extract, or embed that material.
3. After a valid configuration is imported, scan and confirm with your own official account. Connect only to online computers you are authorized to control. Third-party account/service terms and permissions still apply. Login and streaming require a valid configuration.
4. Before signing in, use **Keyboard/mouse test** (`键鼠测试`) to check key, mouse, and touch events in the current Android environment. Implemented controls include left/right/middle mouse buttons, wheel, drag, common key combinations, and touch long-press for right-click. Losing focus releases held keys and mouse buttons.
5. If another session occupies a device, the app asks separately whether to take over. Taking over interrupts that connection; confirm only when authorized.

The public application ID is `org.uviewer.publicclient`. It has a separate release signing identity from local development packages. The APK contains no personal first-run display settings, accounts, sessions, QR codes, device lists, client signing materials, or author servers. Current UI labels are Chinese; translated labels above identify the relevant controls.

## Features and verification limits

| Capability | Current status |
| --- | --- |
| Native Android screens, device list, QR entry point | Implemented; users supply their own account and service |
| H.264 / H.265 MediaCodec → Surface | Compiled; actual support depends on the Android codecs |
| Opus decoding and AAudio playback | Uses platform interfaces; this package is x86_64 only |
| Android keyboard/mouse/touch → existing control channel | Implemented; a local input test is on the home screen |
| ARM phones, other emulators, complete real remote connection | Not accepted as verified in this release; not guaranteed to work |

The APK was rebuilt from clean source and 40 portable core tests ran on a Windows host. Earlier development builds had BlueStacks input/media test records; those are not presented as device or end-to-end verification of this public package. There is no new public runtime screenshot. This README uses neither private-account screenshots nor fabricated remote output. See the [verification record](docs/VERIFICATION.md) for the exact scope.

## Build from source

Requirements: Python 3.12+, JDK 17+, CMake 3.21+, Ninja, Android API 35/build-tools 35.0.0, and NDK r27c (27.2.12479018). On Windows, set `ANDROID_HOME` and `JAVA_HOME` to your own tool installations. No author path is written into the build.

```powershell
python scripts/fetch_deps.py
python scripts/patch_deps.py
python android/prepare-deps.py --sdk --ndk
$tc = Join-Path $env:ANDROID_HOME 'ndk/27.2.12479018/build/cmake/android.toolchain.cmake'
cmake -S . -B .android-build/x86_64 -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$tc" -DANDROID_ABI=x86_64 -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -DUU_SRTP_MBEDTLS=ON -DUU_RESOURCE_MODE=FALLBACK -DUU_BUILD_LABEL=Uviewer-Android-public-0.1.0
cmake --build .android-build/x86_64 --target uviewer --parallel 4
python android/package.py
```

`prepare-deps.py --sdk --ndk` uses verified Windows tool downloads; it does not accept Android SDK terms for you. Install the tools and accept applicable licenses yourself first. Dependency versions/hashes are recorded in `scripts/sources.lock.json` and `android/prepare-deps.py`. Source archives contain the dependency modification files; fetch scripts obtain the corresponding upstream source.

Output: `dist/uviewer-android-v0.1.0-x86_64.apk`. Set `UVIEWER_SIGNING_DIR` to your own APK signing directory. By default, the packager generates a local development signing identity in the current user's Uviewer-Public directory. APK signing and client connection authentication are separate. Release private keys are not in the source; retain your own signing identity for future in-place upgrades.

## Local data, upgrades, and removal

Connection configuration, client ID, sessions, and display settings live in the Android application's private directory. Android automatic backup is disabled, and there is no author-cloud sync. Logs, QR codes, and session files may contain addresses or account information; redact them before reporting an issue.

An upgrade needs the same application ID and signing identity. Public packages do not replace older privately signed packages. Uninstall through Android app settings; this removes that application's data. Keep any configuration you still need before removing the app. Users decide how to migrate between signing identities.

Common issues: failure to install on an ARM phone usually indicates an ABI mismatch. Login being unavailable before configuration import is expected. If a valid import still fails, check your right to use the configuration, its compatibility, account permissions, service status, and the online controlled computer. Continued compatibility with a third-party service is not guaranteed.

## Upstream and changes

The immediate source is [doke69/YOUYOU-Remote-ns](https://github.com/doke69/YOUYOU-Remote-ns); the earlier upstream is [Antman2023/UURemote-ns](https://github.com/Antman2023/UURemote-ns). The port baseline is `2a6782413722a989fb33a26340410c360fc1d56d`, and the Android port commit is `1cbfcfe5f5a92455fc9f594c503cbffaeff98aef`. The full client and protocol foundation come from upstream. Alervery's AI-assisted contribution is the Android platform port and preparation of this separate public release.

| Existing upstream capability | Android adaptation and public-release additions |
| --- | --- |
| Switch/desktop protocol, accounts, signaling, transport, control channels | Java Activity/JNI, Android keyboard/mouse/touch, Surface lifecycle |
| Platform-specific media and display | MediaCodec H.264/H.265/Opus, AAudio |
| Upstream configuration and source dependencies | External connection-configuration import, separate package ID, no personal presets, reusable build |
| Existing core regression | Host test-fixture fixes and MSVC encoding/argument compatibility; actual scope documented |

Code: [Android screens](android/src/org/uviewer/android/MainActivity.java), [input view](android/src/org/uviewer/android/InputPlane.java), [JNI](android/native/jni_core.cpp), and [media](android/native/android_media.cpp). See [credits](docs/credits.md) and [CHANGELOG](CHANGELOG.md).

## License

Application code retains [GPL-3.0-or-later](LICENSE) and upstream attribution. Dependencies retain their respective MPL-2.0, Apache/GPL, BSD, MIT, curl, and other licenses; see [THIRD_PARTY](THIRD_PARTY.md) and `licenses/`. No Switch firmware, SDK binaries, third-party main applications, extracted resources, or authentication materials are distributed. NetEase/Nintendo names identify compatibility targets and imply no official authorization, affiliation, or endorsement. See the [distribution boundaries](docs/distribution.md).
