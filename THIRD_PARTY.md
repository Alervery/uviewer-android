# Third-party components

Application code: GPL-3.0-or-later. Existing authorship remains with doke69/YOUYOU-Remote-ns, Antman2023/UURemote-ns and their contributors; the Android adaptation and release changes are credited separately.

The APK links pinned libdatachannel/libjuice (MPL-2.0), Mbed TLS (Apache-2.0 OR GPL-2.0-or-later), usrsctp and libSRTP (BSD), plog and nlohmann/json and Nayuki QR Code generator (MIT), and libcurl (curl license). Original license texts are in licenses/ and the corresponding pinned upstream sources. Modified MPL source files and their original notices are distributed under scripts/dependency-overrides/ with a hash manifest. Exact revisions/archive hashes are in scripts/sources.lock.json; curl is pinned in android/prepare-deps.py.

Android MediaCodec, Surface, AAudio and NDK APIs are platform facilities. This APK does not bundle FFmpeg, Opus-library binaries, Switch SDKs/firmware, Noto fonts, deko3d, original UU applications, extracted artwork or client connection signing material. Some unused inherited source supports other platforms and retains its original notices; no Switch binary is issued here.

Source acquisition scripts and dependency patches form part of the corresponding build materials. The upstream tarball URLs and verified hashes identify the exact sources; do not substitute an unrelated newer dependency when reproducing the build.

No NetEase, Nintendo or dependency-maintainer endorsement is claimed. Product names identify compatibility targets only.
