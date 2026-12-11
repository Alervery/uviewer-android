[English](README.md) | [简体中文](README.zh-CN.md)

<div align="center">

<img src="./docs/images/app-icon.svg" width="100" alt="Uviewer Android项目图标" />

# Uviewer Android

</div>

基于 [doke69/YOUYOU-Remote-ns](https://github.com/doke69/YOUYOU-Remote-ns) 的 **非官方 Android x86_64 客户端适配**。沿用上游 C++ 账号、信令、WebRTC 和控制通道，在 Android 原生 Activity 中接入键鼠、Surface、MediaCodec 与 AAudio。

当前发行面向 Android 9+ 的 **x86_64 环境**，主要是 BlueStacks Pie64 等兼容环境。它不是 ARM 手机 APK；本项目没有把 Switch 上游作品算成从零原创，也不分发官方被控端或客户端认证材料。

## 下载与第一次使用

1. 在 [Releases](https://github.com/Alervery/uviewer-android/releases/latest) 下载 `uviewer-android-v0.1.0-x86_64.apk`。使用 `SHA256SUMS` 核对 SHA-256 后，安装到 Android 9+ x86_64 环境。
2. 打开 Uviewer。无连接配置时，首页会提示「导入连接配置」。先取得自己**有权使用且与服务兼容**的配置，再用 Android 文件选择器导入；目前格式检查要求 24 字节。本项目不提供、提取或内置这份材料。
3. 配置有效后，用自己的官方账号扫码确认，只连接自己有权控制且在线的电脑。第三方账号/服务条款与权限仍然适用；没有有效配置不能登录或串流。
4. 登录前可用「键鼠测试」检查当前 Android 环境是否送入按键、鼠标和触控事件。鼠标左右中键、滚轮、按住拖动、常用组合键与触屏长按右键按实现支持；失焦会释放已按住的键和鼠标。
5. 设备有会话占用时会单独询问是否接管；接管会中断原连接，应只在自己有权操作时确认。

公开应用 ID 为 `org.uviewer.publicclient`，使用独立发行签名，与本地开发包分开。APK 不含首启个人显示配置、账号、会话、二维码、设备列表、客户端签名材料或作者服务器。

## 功能与验证边界

| 能力 | 当前情况 |
| --- | --- |
| 原生 Android 页面、设备列表与扫码入口 | 已实现；账号和服务仍由用户自行准备 |
| H.264 / H.265 MediaCodec → Surface | 已编译；设备实际支持取决于 Android 编解码器 |
| Opus 解码与 AAudio 播放 | 使用平台接口；当前包仅 x86_64 |
| Android 键鼠/触控 → 原有控制通道 | 已实现；首页有本地键鼠测试 |
| ARM 手机、其他模拟器、真实远端完整链路 | 本次发行未验收，不保证可用 |

本次对干净源码重新构建 APK，并运行 40 项 Windows 主机上的可移植核心测试。此前开发版有 BlueStacks 输入/媒体测试记录，但没有把它当成此公开包的真机或端到端验收。当前没有新的公开运行截图，README 不使用私人账号截图或伪造远端画面。具体范围见 [验证记录](docs/VERIFICATION.md)。

## 源码构建

需要 Python 3.12+、JDK 17+、CMake 3.21+、Ninja、Android API 35/build-tools 35.0.0 和 NDK r27c（27.2.12479018）。Windows 构建工具安装位置由 `ANDROID_HOME`、`JAVA_HOME` 指定；不会写入作者路径。

```powershell
python scripts/fetch_deps.py
python scripts/patch_deps.py
python android/prepare-deps.py --sdk --ndk
$tc = Join-Path $env:ANDROID_HOME 'ndk/27.2.12479018/build/cmake/android.toolchain.cmake'
cmake -S . -B .android-build/x86_64 -G Ninja "-DCMAKE_TOOLCHAIN_FILE=$tc" -DANDROID_ABI=x86_64 -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -DUU_SRTP_MBEDTLS=ON -DUU_RESOURCE_MODE=FALLBACK -DUU_BUILD_LABEL=Uviewer-Android-public-0.1.0
cmake --build .android-build/x86_64 --target uviewer --parallel 4
python android/package.py
```

`prepare-deps.py --sdk --ndk` 使用核对过的 Windows 工具下载，不等于替你接受 Android SDK 的条款；请先自行安装/接受适用许可。依赖版本/哈希见 `scripts/sources.lock.json` 和 `android/prepare-deps.py`。源码归档包含所用依赖修改文件；下载脚本取得对应上游源码。

输出：`dist/uviewer-android-v0.1.0-x86_64.apk`。`UVIEWER_SIGNING_DIR` 可指定自己的 APK 签名目录；默认在当前用户的 Uviewer-Public 目录生成本地开发签名。APK 签名与客户端连接认证材料是两回事。源码不带发行私钥，请保存自己的签名以便后续覆盖升级。

## 本地数据、升级与卸载

连接配置、客户端 ID、会话和显示设置保存在 Android 当前应用私有目录。应用禁止 Android 自动备份，不同步作者云。日志、二维码和会话文件可能包含地址或账号信息，反馈问题前请先脱敏。

升级须使用相同应用 ID 和同一签名；本仓库公开包不会覆盖旧私人签名包。卸载由 Android 应用设置完成，会删除该应用自己的数据。不要为了升级先删除仍需要的配置，跨签名迁移由用户自行决定。

常见问题：ARM 手机上提示无法安装通常是 ABI 不匹配；未导入配置不能登录是预期行为；导入后仍失败需核对配置权利/兼容性、账号权限、服务状态和在线被控端，本项目不保证第三方服务持续兼容。

## 上游与改动

直接来源是 [doke69/YOUYOU-Remote-ns](https://github.com/doke69/YOUYOU-Remote-ns)，更早上游为 [Antman2023/UURemote-ns](https://github.com/Antman2023/UURemote-ns)。本次移植基线为 `2a6782413722a989fb33a26340410c360fc1d56d`，Android 移植提交为 `1cbfcfe5f5a92455fc9f594c503cbffaeff98aef`。完整客户端与协议基础继承上游；Alervery 的贡献是在 AI 辅助下完成 Android 平台移植及本次独立公开发行整理。

| 上游原有能力 | Android 适配及本次新增 |
| --- | --- |
| Switch/桌面的协议、账号、信令、传输和控制通道 | Java Activity/JNI、Android 键鼠与触控、Surface 生命周期 |
| 平台相关媒体与显示 | MediaCodec H.264/H.265/Opus、AAudio |
| 上游配置与源码依赖 | 外部连接配置导入、独立包名、无个人预置、可复用构建 |
| 原有核心回归 | 修复主机测试夹具与 MSVC 编码/参数兼容，记录实际范围 |

实现位置：[Android 页面](android/src/org/uviewer/android/MainActivity.java)、[输入视图](android/src/org/uviewer/android/InputPlane.java)、[JNI](android/native/jni_core.cpp)、[媒体](android/native/android_media.cpp)。其他致谢见 [credits](docs/credits.md)，版本变化见 [CHANGELOG](CHANGELOG.md)。

## 许可

应用代码沿用 [GPL-3.0-or-later](LICENSE)，保留上游署名。依赖分别适用 MPL-2.0、Apache/GPL、BSD、MIT、curl 等许可，见 [THIRD_PARTY](THIRD_PARTY.md) 与 `licenses/`。未分发 Switch 固件、SDK 二进制、第三方主程序、提取资源或认证材料。网易/任天堂名称仅用于说明兼容目标，不表示官方授权、隶属或背书。详见 [分发边界](docs/distribution.md)。
