# YiFei 资源助手 1.0

**这是独立的文件工具。只安装这个 IPA，即使导入完整文件也不能开局。** 它不包含游戏运行时、原版程序、MOD、音乐、地图、作弊菜单或 AI 接管。游戏移植工程仍需玩家在 Mac 上用自己的原版程序生成代码并编译。

## 在 iPhone 或 iPad 上使用

1. 从[发布页](https://github.com/931258065/RedAlert2-iOS-YiFei/releases/tag/resourcekit-1.0)下载 `YiFei-ResourceKit-1.0-unsigned.ipa` 和 `SHA256SUMS`。在 Mac 下载目录运行 `shasum -a 256 -c SHA256SUMS`。适用于 iOS / iPadOS 16 及以上 arm64 设备。安装前需自行签名，无法直接点击安装。
2. 在「文件」里准备已解压的游戏专用目录，确保根目录直接包含所选版本的程序。请勿选整个下载目录。导入会复制其中所有非隐藏普通文件及子目录，跳过符号链接。保留原目录和足够的可用空间。替换会覆盖助手内的旧目录和存档，请先备份。
3. 打开助手，选择「红警 2 1.006」或「尤里的复仇 1.001」，点「选择文件夹」。复制期间请保持前台。也可手动将目录放入「文件 → 本机 → YiFei 资源助手」并命名为 `GameFiles`，然后点「重新检查」。
4. 原版检查 `game.exe` 和 `ra2.mix`，尤里版检查 `gamemd.exe`、`ra2.mix` 和 `ra2md.mix`。程序核对 PE 时间戳，MIX 仅检查非空。MOD 按本移植版的命名识别，原始发行包可能不匹配。扫描结果不证明所有文件完整。助手没有联网下载、上传或执行所选程序的功能。

## 已自行编译游戏的玩家

两个应用的「文件」目录彼此隔离。**可跳过助手**，直接把准备好的 `GameFiles` 放在游戏应用的「文件」根目录。使用助手时，需将其 `GameFiles` 复制到游戏应用目录。请不要覆盖已有存档。

本地移植项目生成代码后，可选用下列命令生成不内置游戏数据的 Xcode 工程。仍然会链接本地重编译逻辑，仅供本地构建。自定义 MOD 需要自行准备移植所需的目录、图标及地图索引等文件。普通原版目录不会自动变成 11 版整合包。

```bash
cmake -S . -B build-external -G Xcode -DCMAKE_TOOLCHAIN_FILE=cmake/ios-arm64.cmake -DRA2_TARGET=gamemd -DYIFEI_EXTERNAL_FILES=ON
open build-external/YurisRevenge.xcodeproj
```

在 Xcode 中设置自己的签名和包标识。启动顺序为应用内置数据、Documents/GameFiles、旧版 Documents 根目录。首次运行前请放入文件，若因缺少文件而退出，请复制后重新启动。开启外部目录选项时会跳过 CMake 的资源预处理和打包。

## 单独构建助手

在已配置 Xcode 的 Apple Silicon Mac 上，从仓库根目录执行。模拟器命令需要一台已启动的模拟器。

```bash
Importer/build.sh iphoneos
swiftc Importer/Library.swift Importer/Tests.swift -o Importer/out/check
Importer/out/check
Importer/build.sh iphonesimulator
```

输出位于 `Importer/out/`。助手只编译 App.swift 和 Library.swift，使用系统框架。测试使用临时合成文件，不需要游戏数据。
