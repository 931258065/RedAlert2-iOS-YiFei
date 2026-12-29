# Command & Conquer: Red Alert 2 & Yuri's Revenge
## [YiFei 资源助手 1.0](Importer/README.md)

[下载未签名工具 IPA](https://github.com/931258065/RedAlert2-iOS-YiFei/releases/tag/resourcekit-1.0) · [导入方法与本地编译](Importer/README.md)

**只能整理和检查文件，不能运行游戏。** 游戏版仍需使用自己取得的文件在 Mac 上构建。两款应用的目录独立，助手不会自动把资源交给游戏。

## YiFei 公开源码预览 · 2026-12-29

[11 版测试表与已知问题](docs/STATUS-2026-12-29.md) · [114 条地图待办](docs/map-gaps.tsv) · [项目发布页](https://github.com/931258065/RedAlert2-iOS-YiFei/releases)

跨构建累计 **2,503 / 2,617** 个版本与地图组合通过开局检查。19 项复查，95 项未测。最新模拟器回归每版只抽测 82 号，11 版均通过。真机长局、结算触控和 AI 强度仍待验收。

本次发布源码与本地封装工具。**没有可直接游玩的游戏 IPA。** 请自行准备合法取得的游戏文件和对应 MOD。原版安装步骤不会自动提供 11 版资源。争霸 4.9 可选的 43×21 旗帜需自行放入 `tools/assets/zb49_china_flag_43x21.pcx`。更新旧工程后请重新生成本地重编译代码。

在 macOS 用 Xcode 完成真机签名构建后，可运行 `tools/package-local.sh "/实际路径/Release-iphoneos/YurisRevenge.app" YiFei-local.ipa`。脚本保留原签名及其设备限制，不上传文件。请勿公开个人描述文件和游戏数据。衍生版请区分名称，保留上游及本项目许可说明。

### Native iPadOS, iOS & visionOS Port (`arm64`)

[![Release](https://img.shields.io/github/v/release/931258065/RedAlert2-iOS-YiFei?color=red)](https://github.com/931258065/RedAlert2-iOS-YiFei/releases)
[![Platform](https://img.shields.io/badge/Platform-iPadOS%2016%2B%20%7C%20iOS%2016%2B%20%7C%20visionOS-blue.svg)](https://github.com/931258065/RedAlert2-iOS-YiFei)
[![Architecture](https://img.shields.io/badge/Architecture-ARM64%20(Apple%20Silicon)-orange.svg)](https://github.com/931258065/RedAlert2-iOS-YiFei)
[![Graphics](https://img.shields.io/badge/Graphics-Metal%20%2F%20SDL2-green.svg)](https://www.libsdl.org/)
[![Engine](https://img.shields.io/badge/Engine-Static%20AOT%20C%20Recompilation-purple.svg)](https://github.com/931258065/RedAlert2-iOS-YiFei)
[![License](https://img.shields.io/badge/License-MIT-lightgrey.svg)](LICENSE)

> *"Welcome back, Commander."*

A native static AOT (ahead-of-time) C recompilation and touch port of Westwood Studios' legendary RTS classics **Command & Conquer: Red Alert 2** (v1.006) and **Yuri's Revenge** (v1.001) for **iPadOS and iOS** on Apple Silicon (`arm64`), based on [MargeLenders/redalert2-ipad](https://github.com/MargeLenders/redalert2-ipad) with touch controls, cheat/AI takeover, version switching, pinch zoom, 120 Hz and HD improvements.

Runs at up to 120 Hz ProMotion with hardware-accelerated Metal/SDL2 graphics, 1280×960 in-battle rendering, widescreen support, virtual on-screen keyboard support, and a complete retro-modern tactical touch HUD.

> **想了解底层原理、x86 如何运行在 ARM64 iPad 上、以及从零到精通的开发指南？请看 [`docs/HOW_IT_WORKS.md`](docs/HOW_IT_WORKS.md)。**

> **公开仓库仅包含原创移植源码、构建脚本与工具**：不包含任何 EA 游戏资源（`ra2-files/`）和由游戏可执行文件反编译/重编译生成的 C 代码（`recomp/gen_game/`、`recomp/gen_yr/`）。详见下方「合法说明」。

---

## 🌟 Highlights & Features

- **100% Native Apple Silicon Execution:** Ahead-of-time (AOT) recompiled static C code (48,000+ native functions) coupled with a clean Win32 high-level emulation (HLE) layer. Zero emulation overhead.
- **Dual Campaign & Skirmish Support:** Both *Red Alert 2* and *Yuri's Revenge* are fully playable with campaigns, skirmish mode, and map expansions.
- **Tailored Touch Controls & Tactical HUD:**
  - Virtual mouse pointer: finger down / drag moves the pointer (hover only) and can reach screen edges for the game's edge scrolling.
  - Tap (lift without moving): left click (select, move, attack, UI buttons).
  - Long press (~500 ms): right click.
  - Two-finger drag pans the battlefield; two-finger pinch zooms the battlefield view 1×–3× while keeping the sidebar and bottom bar fixed and clickable.
  - External mouse support, landscape only (portrait is disabled), and a small in-battle cheat menu handle.
- **Cheat Menu & AI Takeover:** Built-in battle cheat panel (money, power, instant build, superweapons, reveal, invincible, one-hit kill, elite units), AI takeover of the player's house with four strengths plus independent auto-produce / auto-expand / auto-attack switches, and a game-native “版本切换” main-menu button for switching between six RA2/YR versions.
- **HD & High Refresh:** 1280×960 in-battle resolution with sharp integer-prescale scaling on iOS, up to 120 Hz ProMotion frame pacing on supported iPads.
- **Widescreen & High Performance:** Native resolution rendering with dynamic viewport patching and Metal/SDL2 presentation.
- **Self-Contained App Bundles:** When built locally, game assets, mix archives, taunts, movies, and music are packaged inside the `.app` bundle (never committed to this repository).
- **Zero-Friction One-Click Setup:** Built-in interactive setup assistant (`python3 setup.py`) that checks your environment, downloads game files via your own Steam account, configures code signing, and generates ready-to-run Xcode workspaces.

---

## 📋 Prerequisites

To build and install the port onto your iPad or iPhone, you will need:

1. **Mac computer:** Running macOS Sonoma or Sequoia with Apple Silicon (M1/M2/M3/M4 or newer).
2. **Xcode 16+:** Installed from the Mac App Store or Apple Developer portal.
   - Command Line Tools configured: `sudo xcode-select -s /Applications/Xcode.app/Contents/Developer`
   - License accepted: `sudo xcodebuild -license accept`
3. **CMake:** Installed via Homebrew (`brew install cmake`).
4. **Steam Account:** An account that owns *Command & Conquer: Red Alert 2 and Yuri's Revenge* (App ID `2229850`).
5. **iPad or iPhone:** Running iOS/iPadOS 16+ with **Developer Mode** enabled (*Settings → Privacy & Security → Developer Mode*).

---

## 🚀 Quick Start (Automated Setup)

Clone the repository and run the setup assistant:

```bash
git clone https://github.com/931258065/RedAlert2-iOS-YiFei.git
cd RedAlert2-iOS-YiFei

python3 setup.py
```

### What `setup.py` does automatically:
1. **Environment Verification:** Validates `cmake`, `clang`, Xcode iOS SDKs (`iphoneos` and `iphonesimulator`), and arm64 precompiled dependencies (`SDL2`, `FreeType`, `FFmpeg`).
2. **Steam Game Asset Acquisition:** Downloads official Windows game files directly from Valve via official `SteamCMD` into `ra2-files/` and verifies PE timestamps and checksums.
3. **Recompiled C Generation / Validation:** If `recomp/gen_game/` and `recomp/gen_yr/` are missing (as in this public source-only repo), runs the local lifting pipeline (`--lift`, requires `pip3 install capstone`) using **your own** legally acquired game files. Otherwise validates the existing lifted code.
4. **Code Signing Assistant:** Detects your Apple Developer ID or Personal Team in Keychain for automatic signing.
5. **CMake Project Generation:** Generates `RedAlert2.xcodeproj` and `YurisRevenge.xcodeproj` with performance-optimized schemes.
6. **Unified Workspace:** Creates `CommandAndConquer.xcworkspace` and opens it in Xcode.

---

## 🛠️ Compiling & Deploying to iPad

1. In **Xcode**, open `CommandAndConquer.xcworkspace`.
2. Select your target scheme from the top bar:
   - **`RedAlert2`** for Allied & Soviet campaigns and classic skirmish.
   - **`YurisRevenge`** for Yuri's Revenge campaign and expansion units.
3. Change the run destination from *Any iOS Device* to your **connected physical iPad**.

<p align="center">
  <img src="docs/images/xcode-scheme-selection.png" width="420" alt="Xcode Scheme and Destination Selection" />
</p>

4. Check the **Signing & Capabilities** tab:
   - Ensure **Automatically manage signing** is checked.
   - Select your **Team** (e.g. `Your Name (Personal Team)`).
   - If prompted, customize the **Bundle Identifier** to ensure uniqueness (e.g. `com.yourname.redalert2`).
   - Verify that **Provisioning Profile** shows `Xcode Managed Profile` without any red error indicators.

<p align="center">
  <img src="docs/images/xcode-signing-success.png" width="800" alt="Xcode Correct Code Signing Configuration" />
</p>

5. Click **▶ Run** (`Cmd + R`). Xcode will compile, package, sign, and install the game on your iPad.

---

### 🔧 Troubleshooting Code Signing ("The executable is not codesigned")

If Xcode fails during deployment with an alert saying *"The executable is not codesigned"*, check the **Signing & Capabilities** tab of your target.

<p align="center">
  <img src="docs/images/xcode-signing-error-fix.png" width="800" alt="Xcode Code Signing Error State" />
</p>

**Common causes & fixes:**
- **Unknown / Mismatched Team:** If the Team dropdown shows a red `Unknown Name (...)` or `No Account for Team`, open the dropdown and choose your active **Personal Team** associated with your Apple ID.
- **Bundle Identifier Conflict:** If you see `No profiles for 'com....' were found`, change the **Bundle Identifier** to a globally unique string (for example, `com.<your-username>.redalert2`).
- Once resolved, Xcode will display **Provisioning Profile: Xcode Managed Profile** with no error badges, and clicking **▶ Run** will succeed.

---

## 📱 First-Time Launch on iPadOS

If deploying with a free personal Apple ID:
1. When you first tap the game icon on your iPad, iPadOS may show a *"Untrusted Developer"* dialog.
2. On your iPad, navigate to:
   **Settings → General → VPN & Device Management**
3. Under **Developer App**, tap your Apple ID email.
4. Tap **Trust "[Your Apple ID]"** and confirm.
5. Return to the Home Screen and launch **Red Alert 2** or **Yuri's Revenge**.

---

## 📂 Repository Structure

```
.
├── CMakeLists.txt                # Unified CMake build configuration
├── CommandAndConquer.xcworkspace # Multi-project Xcode workspace
├── setup.py                      # Interactive all-in-one setup assistant
├── cmake/                        # iOS arm64 device and simulator toolchains
├── deps/                         # Precompiled iOS arm64 libraries (SDL2, FreeType, FFmpeg)
│   ├── installed-ios/            # Physical device arm64 static libraries
│   └── installed-ios-sim/        # Simulator arm64 static libraries
├── docs/                         # Xcode setup/signing screenshots (no gameplay assets)
├── packaging/                    # Info.plists and asset catalogs (placeholder icons only)
│   └── ios/                      # Asset catalogs and platform configurations
├── recomp/                       # NOT included: generated locally by tools/run_lift.py
│   ├── gen_game/                 # Red Alert 2 lifted code (gitignored, user-generated)
│   └── gen_yr/                   # Yuri's Revenge lifted code (gitignored, user-generated)
├── src/                          # Native C engine, iOS bridge, touch HUD, Win32 HLE
│   ├── platform/ios/             # Metal/SDL2 display bridge, touch event router
│   ├── runtime/                  # Engine hooks, video playback, audio mixer
│   └── win32hle/                 # POSIX Win32 high-level emulation layer
└── tools/                        # Binary lifting, disassembler, and asset utilities
```

---

## 🔬 Recompilation Pipeline & Reproducibility

The recompiled C code is **not included in this public repository** because it is a derivative of EA's copyrighted game binaries. It is generated locally on your machine from your own legally acquired game files by the deterministic lifting pipeline in `tools/`:

1. **Disassembly & Analysis:** `tools/disasm/` decodes the original 32-bit x86 PE binaries (`game.exe` v1.006 and `gamemd.exe` v1.001), reconstructing basic blocks, control flow graphs (CFGs), function prologues/epilogues, and jump tables.
2. **Deterministic AOT Lifting:** `tools/lift/` translates each x86 instruction sequence into semantically equivalent ANSI C routines, preserving Westwood's register conventions and virtual memory layout.
3. **Dispatch & Linkage:** `tools/run_lift.py` generates the function tables (`recomp_dispatch.c`) and symbol headers (`recomp_target.h`) that interface directly with our Win32 HLE runtime (`src/win32hle/`).
4. **Generating the Lift locally:**
   After obtaining the game files from your own Steam copy, generate `recomp/gen_game/` and `recomp/gen_yr/` locally (they are gitignored and must not be redistributed):
   ```bash
   pip3 install capstone
   python3 setup.py --lift
   ```
   You can also run the pipeline directly with `python3 tools/run_lift.py --target game --all` and `--target gamemd --all`.
   The lifting driver reads an analysis catalog from `work/yr/functions.json` (and `work/game/functions.json`), `rtti_seeds.json` and `run_seeds.json`. These analysis files are not included in the public repository; generate them first from your own game files with `tools/disasm/disasm32.py` and `tools/cpp/rtti.py` (see [`docs/HOW_IT_WORKS.md`](docs/HOW_IT_WORKS.md) for the full pipeline).

---

## 🚦 Known Status & Roadmap

| Feature / Subsystem | Status | Notes |
|---|---|---|
| **Single-Player Campaigns** | ✅ Fully Working | Both Allied & Soviet campaigns (RA2 & Yuri's Revenge) playable from start to finish. |
| **Skirmish Mode** | ✅ Fully Working | Full AI battles, custom maps (`.mmx`, `.yro`), rules, and game speed adjustments. |
| **Audio & FMV Movies** | ✅ Fully Working | Hardware Bink video decoding and Westwood audio streaming at full fidelity. |
| **Touch Controls & HUD** | ✅ Fully Working | Tactical radar sidebar, unit grouping gestures, pan/zoom, and on-screen keyboard. |
| **iPadOS Experience** | ✅ Excellent | Tested and optimized for iPad screens (60 FPS, widescreen viewport). |
| **iPhone Experience** | ⚠️ Playable | Functional, but UI density and sidebar scaling are currently tuned primarily for tablets. |
| **LAN / Online Multiplayer** | ⏳ In Progress | Classic IPX/Winsock protocols need modern UDP/NAT traversal adaptation. |
| **Mod Support (.mix injection)**| 🟡 Experimental | Custom game rules and maps load; advanced DLL-based mods (Ares/NPatch) require manual hooks. |

Found a bug or have a suggestion? Please check the list above and open an issue in the tracker!

---

## ❓ Frequently Asked Questions (FAQ)

#### Does this require a paid Apple Developer account?
No. Free Apple IDs (Personal Teams) are fully supported. Note that apps signed with free accounts are valid for 7 days, after which re-running the project from Xcode refreshes the profile.

#### Can I play in the iOS Simulator?
Yes. Pass `--simulator` to `setup.py`:
```bash
python3 setup.py --simulator
```

#### Are game assets included in the repository?
No. To respect Electronic Arts' intellectual property, proprietary game data (`.mix` files, movies, audio, executables and DLLs) is never tracked in git. The setup assistant downloads the official files via your own Steam account with SteamCMD.

#### Are the lifted/recompiled C game sources included?
No. `recomp/gen_game/` and `recomp/gen_yr/` are generated locally from the game binaries you own and are excluded by `.gitignore`. Only the original port harness, Win32 HLE layer, iOS bridge, touch HUD, cheat/AI-takeover code, build scripts and lifting tools are published here.

#### What about app icons and screenshots?
The app icons in this public repository are original placeholder graphics generated for the source release; they are not EA artwork. Gameplay screenshots are not included.

#### What third-party libraries are bundled in `deps/`?
Precompiled open-source Apple Silicon libraries: SDL2 and SDL2_ttf (zlib licenses, license texts under `deps/*/share/licenses`), FreeType (FTL/GPL) and FFmpeg libraries (LGPL/GPL, see upstream projects for their licenses and sources). They are included only to simplify local iOS builds and can be rebuilt/replaced from upstream sources.

---

## 🙏 Credits

- Original port architecture, Win32 HLE layer, AOT lifting pipeline and build scripts: [MargeLenders/redalert2-ipad](https://github.com/MargeLenders/redalert2-ipad) (MIT).
- iPadOS/iOS enhancements in this fork (touch gestures, pinch zoom, native version switch button, cheat menu, AI takeover, 120 Hz, HD rendering): Yi Fei.

---

## ⚖️ Legal Disclaimer

This project is an independent educational and preservation effort and is not affiliated with, endorsed by, or sponsored by Electronic Arts Inc. or Valve Corporation. Command & Conquer, Red Alert, Yuri's Revenge, and Westwood Studios are trademarks or registered trademarks of Electronic Arts Inc. Game assets must be legally acquired via Steam and are not included in this repository. Recompiled game code generated from those binaries is also not included and must be generated locally for personal use. This repository is source-only; see `LICENSE` for the MIT license and intellectual-property notice.
