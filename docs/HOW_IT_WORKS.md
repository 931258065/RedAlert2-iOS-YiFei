# 这个 iPad 版红警2是怎么实现的？—— 从零到精通的原理与开发指南

> 面向完全没接触过模拟器/重编译的读者，也面向想继续改代码的开发者。
>
> 读完你能回答三个问题：
> 1. **为什么 iPad（ARM64）能直接跑 Windows x86 的 `gamemd.exe`？**
> 2. **游戏从启动到出画面，中间经过了哪些层？**
> 3. **我想改功能/修 bug/加 API，应该从哪里下手？**

---

## 0. 一句话总览

这不是 QEMU/Wine/DOSBox 那种“运行时模拟器”，而是：

> **构建期把 x86 机器码翻译成 C 代码（AOT 静态重编译），再用 clang 编译成 ARM64 App；同时用我们自己的 C 代码实现游戏需要的 Win32 API（Win32 HLE），最后用 SDL2/Metal 显示画面和接收触控。**

```text
Steam 正版游戏文件 (gamemd.exe / game.exe + .mix)
        │
        │  ① tools/run_lift.py（Capstone 反汇编 + lift32 翻译）
        ▼
recomp/gen_game/*.c + recomp/gen_yr/*.c     ← 每个 x86 函数变成一个 C 函数
        │
        │  ② 与原创 C 运行时一起 clang 编译（CMake → Xcode）
        ▼
src/runtime     启动、文件/版本/设置、帧调度、游戏钩子
src/win32hle    Win32 API 的软件实现（窗口、GDI、DirectDraw、声音、网络…）
src/platform/ios  SDL2/Metal 窗口、iPad 分辨率、键盘、全屏
        │
        ▼
YurisRevenge.app (arm64) → 签名安装到 iPad
```

运行时示意图：

```text
  触控/鼠标/键盘
        │ SDL2 事件
        ▼
  win32hle/screen.c ──► 合成 Win32 鼠标/键盘消息 ──► user32.c 消息队列
                                                       │
                                                       ▼
  重编译后的游戏 C 代码（原版逻辑，全局寄存器模型）
        │ 调用 Win32 API（IAT 绑定到 HLE shim）
        ▼
  kernel32 / user32 / gdi32 / ddraw / dsound / wsock32 …
        │ 写入软件 DirectDraw 表面
        ▼
  hle_dd_frame() ──► screen.c 转成 SDL 纹理 ──► Metal ──► iPad 屏幕
```

---

## 1. 核心问题：x86 程序怎么在 ARM64 iPad 上跑？

### 1.1 不是“模拟 CPU”，而是“提前翻译”

原版游戏 `gamemd.exe` 是 32 位 x86 Windows PE 程序。普通模拟器会在运行时逐条解释 x86 指令；我们只在**电脑上构建时**做一次翻译：

- 用 Capstone 把 `.text` 段反汇编成 x86 指令；
- 用 `tools/lift/lift32.py` 把每条 x86 指令翻译成等价的 C 语句；
- 例如 `mov eax, [ebp+8]` 会变成类似 `g_eax = MEM32(g_ebp + 8);`；
- 每个原函数变成一个 C 函数 `sub_00531F60(...)`，统一放进函数派发表；
- 最后由 clang 把 C 代码编译成 ARM64 机器码。

所以 App 里**完全没有任何 x86 指令**，也不需要 Rosetta / JIT / 可执行内存页。运行速度接近原生 C 程序。

### 1.2 32 位地址空间怎么放到 64 位 iPad 上？

原版程序里到处是 32 位“客户机地址”（Guest VA），例如 `0x00400000`、`0xA83D4C`。64 位 iPad 上不能直接把 32 位地址当本机指针用，于是：

- `src/win32hle/guest_mem.c` 在 64 位主机上预留一整块 4GB 虚拟地址空间，基址叫 `g_mem_base`；
- 客户机 VA 转主机指针：`hle_ptr(va)` = `g_mem_base + va`；
- 读写宏：`MEM8(va)` / `MEM16(va)` / `MEM32(va)` / `MEMD(va)` 都自动加上基址；
- PE 文件按它原本的 ImageBase（如 `0x400000`）映射到这块空间里，所以游戏里写死的地址和指针仍然成立；
- 所有要交给游戏的内存（堆、线程栈、窗口结构、DirectDraw 表面）都必须来自 `hle_alloc` / `hle_vm_reserve` / `hle_scratch`，不能拿宿主机的 `malloc` 指针直接塞给游戏。

### 1.3 CPU 状态存在哪里？

`recomp/gen_*/` 生成的 C 代码不使用真实 CPU 寄存器，而是用一组全局变量模拟 x86 寄存器：

- 通用寄存器：`g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi`
- 标志位、FPU 栈、MMX/SSE 状态由 `lift32.py` / `lift32_sse.py` 生成为对应的 C 变量和辅助函数；
- 原程序调用函数时会走 `RECOMP_CALL` / 函数派发表；
- 原程序调用 Win32 API（导入表 IAT）时，地址会被绑定到我们的 C shim（见第 2 节）。

因为寄存器是全局变量，原版游戏的多线程需要被串行化：`host_lite.c` 提供“机器锁（machine lock）”和每个线程独立的 TIB，重编译代码和 HLE 调用都在锁保护下进入，避免两个线程同时改同一组全局寄存器。

### 1.4 间接调用、虚函数和回调怎么办？

MSVC 编译的 C++ 程序大量使用虚函数和函数指针。处理方式：

- `tools/cpp/rtti.py` 从 PE 的 RTTI 里恢复类、虚表、虚函数地址；
- 反汇编和重编译时把已知函数地址写入 `recomp_dispatch_table`（按地址排序）；
- 运行时遇到间接调用，就按目标 VA 在派发表里二分查找对应 C 函数；
- 如果原函数地址不在表里，会走 `recomp_lookup` 的兜底逻辑，日志会提示缺少哪个函数（方便补翻）；
- 宿主 C 代码要主动调用游戏函数时，用 `hle_call_guest(va, ...)` 或 `hle_call_guest_method(...)`，它会切回 guest 寄存器上下文执行。

### 1.5 为什么不直接做模拟器？

- 性能：静态重编译直接变成 ARM64 原生代码，没有解释/JIT 开销；
- 兼容性：RA2/YR 是纯 32 位编译器产物，不依赖自修改代码（除少数 Ares/Phobos 之类会改 exe 机器码的 DLL mod，那些无法直接支持）；
- 可调试：每个原函数都是可读的 C 函数，断点、日志、单步都容易；
- 可移植：只要实现 Win32 API 子集（HLE），就能在 macOS / Linux / iOS 上跑。

---

## 2. 从零构建：一条命令背后做了什么？

`setup.py` 是总控脚本，主要步骤：

1. 检查 Python、CMake、Xcode、SteamCMD 等环境；
2. 用 SteamCMD（登录自己的 Steam 账号）下载正版 RA2/YR 文件，整理到 `ra2-files/`；
3. 准备反编译/重编译所需的 `work/` 分析目录（函数目录 `functions.json`、RTTI 种子等）；
4. 如果 `recomp/gen_game/`、`recomp/gen_yr/` 不存在，调用 lifting 流程生成（需要 `capstone`）；
5. 用 CMake 生成 Xcode 工程并打包 App、配置签名。

> 公开仓库**不包含** `ra2-files/` 和 `recomp/gen_*`。你需要自己的正版游戏副本，并在本地生成它们；详见第 8 节法律边界。

### 2.1 lifting 流水线拆解

相关文件：

- `tools/run_lift.py`：驱动脚本（针对 `gamemd.exe` 或 `game.exe`）
- `tools/pe/pe_analyze.py`：解析 PE 结构、段、导入表、导出表
- `tools/disasm/disasm32.py`：递归反汇编、生成函数目录
- `tools/cpp/rtti.py`：恢复 RTTI 类/虚表/虚函数种子
- `tools/lift/lift32.py`、`lift32_sse.py`：x86→C 翻译器
- `tools/lift/generate.py`：函数范围分析、调用闭包、写 C 分块文件

`run_lift.py` 的关键步骤：

1. 读取 `work/<target>/functions.json`（函数地址/长度/调用关系目录）；
2. 合并 RTTI 种子 `rtti_seeds.json`，补上只通过虚表可达的函数；
3. 从入口点和种子做调用闭包（`--all` 则翻译目录里的全部函数）；
4. 用 Capstone 反汇编每个函数，`lift32` 翻译成 C；
5. 应用补丁表：
   - `HOOKS`：把某些原函数替换成手写 C 实现（例如调试打印 `debuglog`）；
   - `WIDESCREEN_UI_PATCHES` / `HD_VOXEL_PATCHES` 等：在翻译期修正宽屏 UI、HD 模型相关代码；
6. 生成：
   - `recomp/gen_yr/recomp_XXXX.c`（每 400 个函数一个文件）
   - `recomp_dispatch.c` / `recomp_target.h`（派发表、目标地址常量）

在公开仓库里，`work/` 目录也不附带（它是对游戏二进制的分析数据）。重新生成时可先用 `tools/disasm/disasm32.py`、`tools/cpp/rtti.py` 生成函数目录与种子，或在已有分析目录基础上运行 `python3 tools/run_lift.py --target gamemd --all`。

> 注意：`run_lift.py` 会校验 exe 的 PE 时间戳，只支持 Steam/EA App 的指定版本（YR 1.001 / RA2 1.006）；CD 版或改过的 exe 需要重新生成地址表。

---

## 3. Win32 HLE：把 Windows API 换成自己的 C 代码

原版游戏导入大量 Windows DLL 函数。我们没有在 iPad 上跑 Windows，而是实现了它实际用到的那部分 API，称为 **Win32 HLE（High-Level Emulation）**。

### 3.1 Shim ABI：C 函数怎么伪装成 stdcall API？

游戏调用导入函数时，CPU 栈布局是：

```text
g_esp -> [返回地址][arg0][arg1][arg2]...
```

HLE 里的每个 API 都是一个普通 C 函数，通过宏读取参数和返回：

```c
void u_MessageBoxA(void) {
    uint32_t hwnd = A32(0);
    const char *text = ASTR(1);
    const char *cap  = ASTR(2);
    uint32_t type = A32(3);
    ...
    RET(1, 4);   /* 设置 eax=1，并弹出返回地址 + 4 个参数（stdcall） */
}
```

- `A32(i)` 读第 i 个 32 位参数；
- `APTR(i)` / `ASTR(i)` 把 guest VA 转成宿主机指针；
- `RET(eax, argc)` / `RETV(argc)` / `RETP(ptr, argc)` 设置返回值并恢复栈；
- 如果 API 需要回调游戏（例如 `EnumChildWindows` 回调、窗口过程），使用 `hle_call_guest()` 进入重编译代码；
- 每个模块通过 `win32hle_register(...)` 注册“DLL 名 + 函数名/序号 → C 函数”的映射，PE 导入表绑定时就解析到这些 shim。

### 3.2 各模块职责

| 模块 | 作用 |
|---|---|
| `src/win32hle/guest_mem.c` | 4GB guest 地址空间、VirtualAlloc/Release、堆、线程 scratch |
| `src/win32hle/pe_loader.c` | 读取 PE、映射 sections、重定位、绑定 IAT |
| `src/win32hle/kernel32.c` / `kernel32_ext.c` / `kernel32_crt.c` | 进程/线程、时间、堆、TLS、临界区/事件/互斥、文件、CRT 辅助 |
| `src/win32hle/user32.c` | 窗口树、消息队列、对话框模板、标准控件（按钮/编辑框/列表/组合框…）、焦点/捕获、键鼠状态 |
| `src/win32hle/gdi32.c` / `gdidc.c` | GDI 对象、DIB、StretchBlt/StretchDIBits 软件像素拷贝 |
| `src/win32hle/ddraw.c` | 软件 DirectDraw：表面、调色板、裁剪器、Blt/BltFast、拉伸/色键；**主表面就是最终画面来源** |
| `src/win32hle/dsound.c` | DirectSound 软件混音器，SDL2 音频线程按缓冲区频率/音量/声像播放 |
| `src/win32hle/winmm.c` | 多媒体定时器、waveOut 占位、时间函数、MCI stub |
| `src/win32hle/bink.c` | Bink 视频通过 FFmpeg（libavformat/libavcodec）解码，音频送入 DirectSound |
| `src/win32hle/mss.c` | Miles Sound System 的 RIB/ASI 接口，MP3 解码走 FFmpeg |
| `src/win32hle/storage.c` | OLE 结构化存储（复合文档）读写，存档格式兼容 Windows |
| `src/win32hle/wsock32.c` | Winsock 1.1 → BSD sockets；IPX 通过 UDP 模拟（IPXEmu 兼容） |
| `src/win32hle/advapi32.c` | 内存注册表、VERSION/SHELL32/COMCTL32 小函数 |
| `src/win32hle/ole32.c` | COM 基础与宿主注册 COM 类；Blowfish 等由 runtime 注册 |
| `src/win32hle/hle_path.c` | Windows 路径 ↔ POSIX 路径、盘符映射、大小写不敏感查找 |
| `src/win32hle/host.c` / `host_lite.c` | 宿主驱动：注册模块、映射 PE、绑定 IAT、运行入口、机器锁/派发查找 |
| `src/win32hle/screen.c` | SDL2 窗口/渲染器、画面呈现、缩放模式、触控 HUD、双指缩放、消息泵 |
| `src/win32hle/cheats.c` / `.h` | 作弊面板、直接读写 guest 内存/调用 guest 函数、AI 接管 |
| `src/win32hle/modeswitch.c` | 版本切换面板、mix 覆盖与重启 |
| `src/win32hle/mobile_*.h` / `touch_gesture_selftest.c` | 移动端触控手势状态机、HUD 绘制、自测 |

另外还有一些自测文件 `*_selftest.c` 和 `build_selftests.sh`，可以在桌面端用 `SDL_VIDEODRIVER=dummy` 单独验证 HLE 模块，不需要启动整个游戏。

### 3.3 游戏启动过程

`src/runtime/main.c` 是 App 的 `main`（iOS 下由 SDL2 的 `SDL_main` 接管）：

1. 解析启动参数（iOS 默认 `run=1`，从 App Bundle 读取 `ra2-files`，`Documents/` 作为覆盖目录用于存档/配置）；
2. 初始化 win32hle：注册各 HLE 模块、COM 类、驱动目录映射、预创建互斥量等；
3. `recomp_pe_map` 把 `gamemd.exe`（或 `game.exe`）映射到固定基址，绑定导入表；
4. 读取版本模式（`mode.txt` + `hle_mode_apply_overrides` 覆盖 `expandmd*.mix`）；
5. 读取 `ra2.ini` 与命令行设置（缩放、分辨率等）；
6. `hle_screen_open()` 创建 SDL2 窗口和 Metal 渲染器；
7. iOS 下 `ios_display_get_target_resolution()` 返回对局分辨率（iPad 4:3 为 1280×960），`host_set_shell_resolution(800, 600)` 设置主菜单分辨率；
8. 安装钩子：`frame_pump`、`hle_screen_compose_hook`、`hle_screen_pan_hook`；
9. `hle_call_guest(ra2_entry_va, ...)` 进入原版入口函数；
10. 游戏自己创建 Win32 窗口、对话框、DirectDraw 表面、消息循环，全部由 HLE 承接。

游戏主循环大致是：

- 游戏线程：处理消息、运行逻辑、渲染到 DirectDraw 主表面（16bpp 系统内存）；
- 主线程/SDL 消息泵：轮询触控/鼠标/键盘事件并通过 `hle_input_*` 转成 Win32 消息；
- `screen.c` 的 `present()`：每帧取主表面像素，上传成 SDL 纹理，按当前缩放模式画到屏幕；
- `frame_pump` 周期检查并设置游戏内分辨率等运行期参数。

---

## 4. 画面、触控与 iPad 专属优化

### 4.1 渲染链路

- DirectDraw 主表面是软件内存（16 位 RGB565），`ddraw.c` 提供 `hle_dd_frame()` 给外部读取；
- `screen.c` 每帧把像素转换成 `SDL_PIXELFORMAT_RGB888` 纹理；
- 桌面/模拟器使用 SDL2 渲染器（iOS 上底层为 Metal）；
- 缩放模式在 `screen.c` 中实现：
  - `sharp`：整数倍最近邻预放大（`g_pre` 纹理）再双线性收尾；
  - `smooth`：线性过滤；
  - `crt`：扫描线遮罩；
  - `nearest` / `integer`：最近邻/整数倍；
- 公开版在 iOS 上也启用了 `sharp` 路径，并将对局内部分辨率设为 1280×960，主菜单保持 800×600；这样 2752×2064 的 13 寸 iPad 屏幕上像素清晰且黑边/留边可控。

### 4.2 触控手势模型

`screen.c` 把 SDL finger 事件映射成虚拟鼠标 + 手势：

- **单指按下/拖动**：移动虚拟鼠标（hover），可到达屏幕边缘触发游戏边缘滚屏；
- **单指快速抬起（未移动）**：左键点击（选择、移动、攻击、点按钮）；
- **单指长按约 500ms**：右键点击；
- **双指拖动**：战场平移，直接改 `TacticalClass` 的镜头坐标（`on_screen_pan` 写入 `tactical + 0xD74/0xD78`，并置位 `+0xD7D`）；
- **双指捏合**：缩放战场画面 1×–3×：
  - 缩放只作用于战术地图区域（左侧 `w-168`、上方 `h-32`）；
  - 右侧 168px 建造栏和底部 32px 控制栏始终以原尺寸覆盖绘制，保持可点击；
  - 触摸命中在 `to_game_ex()` 里区分 UI 区域与地图区域，缩放时自动换算坐标；
  - 缩放状态在离开战斗时自动复位；
- 额外支持外接鼠标/键盘（SDL 事件直接转发为 Win32 消息）。

相关代码：触控逻辑主要在 `screen.c` 的 `SDL_FINGERDOWN/MOTION/UP` 分支、`view_update()`、`zoom_apply()`、`to_game_ex()`；手势状态机在 `mobile_touch_gesture.h`、`mobile_pan.h`、`mobile_rubber_band.h`。

### 4.3 120Hz / ProMotion

- `packaging/ios/Info-yr.plist` / `Info-ra2.plist` 中包含 `CADisableMinimumFrameDurationOnPhone = true`，允许系统超过 60Hz；
- `screen.c` 的 `PRESENT_MIN_MS` 在 iOS 上为 7ms（约 142Hz 上限），桌面为 15ms；
- `ios_display_bridge.m` 记录屏幕最大刷新率（真机 ProMotion 为 120Hz）；
- 实际帧率还受游戏逻辑/渲染循环限制，120Hz 主要改善卷屏、指针、菜单动画的顺滑度，不会改变原版单位速度和逻辑节奏。

### 4.4 iOS 全屏修复

iPadOS 17 如果缺少启动屏配置，会把 App 放进 1024×768 兼容窗口。`Info-yr.plist` / `Info-ra2.plist` 中加入：

```xml
<key>UILaunchScreen</key>
<dict/>
```

之后窗口铺满真机屏幕（如 1376×1032 点 / 2752×2064 像素），`screen.c` 日志 `[screen] fill: window ... renderer ... game ...` 可用来确认。

---

## 5. 主菜单“版本切换”与作弊/AI 接管

### 5.1 版本切换

- 游戏内可切换 6 个版本：`YR`（尤里的复仇）、`RA2`（原版）、`GH`（共和国之辉）、`DDLYGH`（尤里版新共辉）、`TR`（第三帝国）、`ZDYT`（防守模式1）；
- 选择结果写入 `Documents/mode.txt`；
- 下次启动时 `hle_mode_apply_overrides()` 根据版本覆盖 `expandmd97.mix` / `expandmd02.mix` / `expandmd94.mix`，从而加载对应版本规则包；
- 主菜单按钮是真正的 Win32 owner-draw 原生按钮：
  - `user32.c` 的 `create_dialog()` 在资源 0xE2 的主菜单对话框创建时注入一个 `Button` 控件（BS_OWNERDRAW，位置在“选项”下方空槽）；
  - 文本用 CSF 键 `GUI:VersionSwitch`，`ra2-files/ra2md.csf` 中已追加对应“版本切换”标签；
  - 点按钮时 `button_click()` 识别该控件并调用 `hle_modeswitch_open()` 打开版本选择面板；
  - 因为按钮是游戏自己的原生 owner-draw 控件，所以红色金属皮肤、悬停/按下动画与原生按钮完全一致。

### 5.2 作弊面板

`cheats.c` 通过直接读写游戏内存和调用游戏函数实现效果（地址针对 YR 1.001 引擎）：

- 全局地址：玩家房屋 `0xA83D4C`、房屋数组 `0xA80228`、工厂数组 `0xA83E30`、超武数组 `0xA83CB8`、科技数组 `0xA8EC78`、地图实例 `0x87F7E8`；
- 结构体偏移：金钱 `House+0x30C`、电力 `+0x53A4/+0x53A8`、是否人类 `+0x1EC`、是否玩家控制 `+0x1ED` 等；
- 函数调用：如地图全开调用 `0x577D90`（`FUNC_MAP_REVEAL`），作弊按钮通过 `hle_call_guest_method()` 调回游戏代码；
- 功能包括：无限金钱、无限电力、瞬间建造、超武就绪、地图全开、无敌、一击必杀、三星单位、加钱、立即获胜、AI 接管及其子开关。

### 5.3 AI 接管原理

不是自己写一套 AI，而是把玩家房屋（House）的引擎标志切换成 AI 模式，让游戏自己的 `HouseClass::AI` 接管：

- 保存玩家房屋的原始状态：`IsHuman`、`InPlayerControl`、`Production`、`AutoCreate`、`AITriggers`、`AutoBase`、难度与各类加成倍率；
- 写入 AI 标志并选择难度 0–3（简单/普通/困难/变态），变态模式在困难基础上再乘算火力/护甲/造价/建造速度等倍率；
- 玩家可通过 3 个独立开关控制 AI 行为：
  - `AI自动造兵` → `Production` / `AutoCreate`
  - `AI自动扩建` → `AutoBase`
  - `AI自动进攻` → `AITriggers`
- 关闭接管或离开战斗时，恢复保存的原始状态，把控制权还给玩家；
- 菜单关闭时左上角显示“AI接管中 · 强度”提示。

---

## 6. 改代码实战：从哪下手？

### 6.1 想新增一个 Win32 API？

1. 用 `grep` 在 `src/win32hle/` 找类似函数，比如 `user32.c` 里的 `u_GetWindowTextA`；
2. 写 shim：

```c
void u_MyNewApi(void) {
    uint32_t hwnd = A32(0);
    ...
    RET(result, 2);   /* 2 个参数（stdcall） */
}
```

3. 在该模块导出的 `win32hle_shim` 表（例如 `user32.c` 末尾的 `win32hle_user32[]`，以 `{ 0, 0 }` 结尾）中加：

```c
{ "MyNewApi", u_MyNewApi },
```

   该模块在启动时由 `win32hle_register(win32hle_user32)` 注册；如果新增的是全新 DLL，需要在 `host.c`/`main.c` 的初始化里调用 `win32hle_register`。

4. 重新构建后看启动日志：`mapped ... N imports not implemented yet`；若还有未实现的导入，`hle_resolve_or_stub` 会给出名称，按同样方式补齐；
5. 桌面自测：`cd src/win32hle && ./build_selftests.sh`（需 SDL2/SDL2_ttf）。

### 6.2 想修一个游戏逻辑 bug？

- 先看日志中的 `sub_XXXXXXXX`（当前执行的函数地址）和最后一次 import；
- 在本地生成的 `recomp/gen_yr/` 里找到对应 `.c` 文件阅读翻译后的逻辑（**公开仓库不能提交这些文件**）；
- 可选修法：
  1. **运行期 HLE 修补**：在 C 侧改相关内存/标志；
  2. **翻译期 hook**：在 `tools/run_lift.py` 的 `HOOKS` 表里用地址替换成 `src/runtime/` 里手写的 `ra2_hook_*` 函数；
  3. **翻译期补丁**：像 `WIDESCREEN_UI_PATCHES` / `HD_VOXEL_PATCHES` 那样对生成的 C 做定点修改。

### 6.3 想加/改一个触控 UI？

- 所有触屏叠加 UI 都画在 `screen.c` 的渲染器像素坐标里（例如 `cheats.c` 面板、`modeswitch.c` 面板、`mobile_touch_hud.h` 的按钮），不会影响游戏内部 800×600 / 1280×960 坐标；
- 触控事件统一在 `screen.c` 的 SDL 事件循环里分发：
  - 先用 `hle_cheats_touch_down/up` 判断是否点到作弊面板；
  - 再用触控 HUD / 版本面板判断；
  - 剩余交给 `MobileTouchGesture` 和游戏鼠标映射；
- 双指缩放相关变量：`g_zoom`、`g_zoom_cx`、`g_zoom_cy`、`g_view`、`g_dst`；绘制时注意 UI 固定区域（168px 右栏、32px 底栏）不要被缩放。

### 6.4 想改主菜单/对话框布局？

- 主菜单是资源 ID `0xE2` 的 Win32 对话框模板，在 `user32.c` 的 `create_dialog()` 创建；
- DLU 到像素换算：`px = x * 6 / 4`，`py = y * 13 / 8`；
- 主菜单按钮列：SinglePlayer、WWOnline、Network、Movies、Options、ExitGame，空闲槽位在 Options（y=378px）与 Exit（y=536px）之间；
- 注入控件时可以用 `hle_create_window(0x4 /*Button*/, ..., BS_OWNERDRAW, ...)`；
- 文本如果是 CSF 键，需要对应 `ra2md.csf` 条目（本地资源文件，不提交到仓库）。

### 6.5 iOS 构建与真机调试

- 工程生成/构建命令通常在 `setup.py` 或 Xcode workspace；命令行可用 xcodebuild：
  - 模拟器验证：`xcodebuild -project build-yr-sim/YurisRevenge.xcodeproj ... -destination 'platform=iOS Simulator,id=...' build`，再用 `xcrun simctl install/launch/io screenshot`；
  - 真机：`xcodebuild -project build-yr-dev/YurisRevenge.xcodeproj ... -destination 'id=<UDID>' -allowProvisioningUpdates DEVELOPMENT_TEAM=<TEAM> build`，再 `xcrun devicectl device install app` / `process launch`；
- 查看运行日志：`--console`（模拟器）或 Xcode Devices and Simulators 的控制台；
- 开发期关键日志：
  - `[screen] fill: window WxH, renderer WxH, game WxH`：窗口与分辨率；
  - `[mobile] Universal display: target in-game WxH`：iOS 目标内部分辨率；
  - `[mode] active version: ...`：当前版本；
  - `[ios_display] promotion refresh ...`：刷新率检测；
  - `mapped ... N imports not implemented yet`：缺失的 Win32 API。

---

## 7. 小白速成学习路线（建议顺序）

### 第 0 步：先能跑起来

1. 按 README 的 Setup 步骤准备正版游戏文件；
2. 先用模拟器跑通，改一个小地方（例如改 `screen.c` 里一行日志），确认能重新编译看到效果。

### 第 1 步：建立整体心智模型（半天）

记住这三层就够：

- **Guest（游戏）**：原版 x86 逻辑，已被翻译成 C，读写一块 4GB 的 guest 内存；
- **HLE（Windows 替身）**：实现 Win32 API，把 Windows 窗口/GDI/DirectDraw/声音/网络接到宿主平台；
- **Present/Input（宿主壳）**：SDL2/Metal 显示和触控输入，把用户操作翻译成 Win32 消息。

### 第 2 步：按这个顺序读代码

1. `setup.py` 和 `CMakeLists.txt`：知道构建产物怎么来的；
2. `src/runtime/main.c`：启动、映射、绑定、入口调用；
3. `src/win32hle/win32hle.h` + `host_lite.c`：shim ABI、寄存器模型、机器锁；
4. `src/win32hle/pe_loader.c` + `guest_mem.c`：PE 映射与 guest 内存；
5. `src/win32hle/screen.c`：呈现循环、缩放、事件分发、触控与缩放；
6. `src/win32hle/user32.c`：对话框、控件、消息队列（看 `create_dialog` 和 `button_click`）；
7. `src/win32hle/ddraw.c`：主表面像素是怎么产生的；
8. `src/win32hle/cheats.c` / `modeswitch.c`：如何从 HLE 侧读写游戏状态；
9. `tools/run_lift.py` / `tools/lift/lift32.py`：如果想深入研究静态重编译。

### 第 3 步：动手练习（由易到难）

1. **加一条日志/改一个常量**：在 `screen.c` 改 `PRESENT_MIN_MS` 或在 `main.c` 打印目标分辨率；
2. **加一个作弊开关**：在 `cheats.h` 加字段 → `cheats.c` 加行、绘制/点击处理、tick 中读写内存；
3. **加一个 HLE API**：选游戏导入表里未实现的函数，按 6.1 实现并自测；
4. **改触控体验**：调整长按阈值、双指平移速度、缩放范围上限（`g_zoom` 限制在 `view_update()` / `zoom_apply()`）；
5. **理解重编译**：用自己合法拥有的游戏文件运行一次 `--lift`，对比生成的 C 和原 x86 指令。

### 第 4 步：调试与排错技巧

- **卡死/找不到函数**：看日志 `in sub_XXXXXXXX`，说明重编译缺少/翻译错了某函数；用 `--watchdog` 定时打印位置；
- **缺 API**：启动日志 `N imports not implemented yet`，或 `--trace` 看最后一个 import；
- **画面不对**：用 `--dump-frames DIR` 导出 BMP，看是 guest 侧画面的问题还是 `screen.c` 缩放/裁剪问题；
- **触控错位**：检查 `to_game_ex()` 与 `game_to_screen()` 是否和当前 `g_view`/UI 区域（右 168、底 32）一致；
- **主菜单按钮无效**：检查控件 ID 是否被 `button_click()` 正确拦截、DLU 坐标是否落在槽位、CSF 文本是否存在；
- **多线程崩溃**：guest 线程共享寄存器，确认 HLE 回调/guest 调用都在机器锁保护范围内；
- **自测**：改完 HLE 模块后先跑 `src/win32hle/build_selftests.sh`。

### 常用术语速查

| 术语 | 含义 |
|---|---|
| Guest / Host | 被移植的原程序 / 当前运行它的 iPad/电脑环境 |
| VA | 客户机虚拟地址（32 位，如 `0x00400000`） |
| PE | Windows 可执行文件格式（exe/dll） |
| IAT | PE 导入地址表，记录调用了哪些 DLL 函数 |
| AOT / 静态重编译 | 构建时把 x86 指令翻译成 C 再编译成 ARM64 |
| HLE | 用 C 实现 Win32 API，替代真实 Windows DLL |
| Shim | 一个伪装成 Win32 API 的 C 函数 |
| DLU | 对话框坐标单位（4 DLU x = 6px，8 DLU y = 13px） |
| Primary Surface | DirectDraw 主表面，游戏最终画面的像素缓冲 |
| MIX / CSF | 原版资源归档 / 本地化字符串表（属于游戏资源，不提交） |
| RTTI | C++ 运行时类型信息，可恢复类与虚函数地址 |

---

## 8. 开源与法律边界（重要）

这个仓库只发布**我们自己的原创代码和工具**：

- **包含**：`src/`、`tools/`、`CMakeLists.txt`、`setup.py`、`packaging/`（占位图标与配置文件）、`deps/` 开源依赖库、文档；
- **不包含**：
  - `ra2-files/`：EA 的游戏资源（`.mix`、`.csf`、电影、音乐、地图、原始 exe/dll）；
  - `recomp/gen_game/`、`recomp/gen_yr/`：由原版二进制重编译生成的 C 代码；
  - 原版美术图标和游戏实机截图（仓库内 App 图标为原创占位图）。

要运行游戏，你必须：

1. 自己合法拥有 RA2/YR（如 Steam 版）；
2. 使用自己的游戏文件在本地生成 `recomp/gen_*`；
3. 不要把生成后的代码、游戏资源或包含它们的整包 App 提交/分发到公开仓库。

本项目和 Electronic Arts、Westwood、Steam/Valve 没有任何关联；Command & Conquer、Red Alert、Yuri's Revenge 等商标归其各自权利人所有。代码采用仓库根目录 `LICENSE` 中的 MIT 许可（并保留原项目版权声明）。

---

## 9. 常见问题 FAQ

**Q：为什么需要原版 `gamemd.exe`？不能用开源重制版替代吗？**
A：静态重编译是翻译原版二进制的机器码，逻辑、数值、资源格式都来自原版；没有原版文件就没有可翻译的目标。OpenRA 是另一套重写引擎，不是这个项目。

**Q：能不能直接装到没越狱的 iPad？**
A：可以，需要 Apple 开发者签名（免费账号 7 天签名或付费开发者账号），用 Xcode/命令行构建并安装；不需要越狱。

**Q：为什么自己改的 mod/补丁不一定能运行？**
A：Ares/Phobos 之类通过修改 `gamemd.exe` 机器码或注入 DLL 的 mod 不适用于已静态重编译的代码；纯替换 rules/art/mix 的 mod 可以通过 mod 目录加载。

**Q：120Hz 下游戏逻辑会变快吗？**
A：不会。逻辑更新节奏保持原版，只是呈现/滚动/指针更顺滑。

**Q：我加了新功能怎么发布？**
A：只提交原创源码改动，不要 `git add ra2-files/`、`recomp/gen_*` 或任何游戏素材；确认 `git status` 干净后再推送。
