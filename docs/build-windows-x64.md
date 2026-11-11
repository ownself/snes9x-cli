# Windows x64 本地构建

本仓库保留上游的 Visual Studio 工程设置（v141_xp / Windows SDK 8.1）。
本地脚本通过 MSBuild 参数覆盖工具链，不修改模拟器源码或上游工程。

## 已验证环境

- Visual Studio 2019，安装“使用 C++ 的桌面开发”，MSVC v142
- Windows SDK 10.0.19041.0
- Git
- DirectX SDK June 2010 的 Include 和 Lib/x64 文件
- Windows PowerShell 5.1

## DirectX 依赖

旧的 XAudio2 2.7 接口需要 June 2010 SDK，不能直接用 Windows 10 SDK 的
XAudio2 头文件替代。默认布局：

```text
build-windows/directx/DXSDK/Include/XAudio2.h
build-windows/directx/DXSDK/Lib/x64/...
```

当前工作目录已从之前成功构建的仓库复制了这些 SDK 文件，**没有复制 EXE、OBJ
或其他中间产物**，也没有安装系统 SDK。

在新机器上，可从微软官方下载：
https://www.microsoft.com/en-us/download/details.aspx?id=6812

下载 DXSDK_Jun10.exe 后，用 7-Zip 提取（在仓库根目录执行）：

```powershell
7z x .\DXSDK_Jun10.exe '-o.\build-windows\directx' 'DXSDK/Include/*' 'DXSDK/Lib/x64/*'
```

也可以使用已安装的 June 2010 SDK，通过脚本的 `-DirectXSdkDir` 指定根目录。
SDK 文件和产物都由 `.gitignore` 排除，不应提交第三方 SDK 到仓库。

## 构建与打包

在仓库根目录执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-windows-x64.ps1 -Package
```

脚本自动初始化递归子模块，并执行 `Release Unicode | x64` 构建。
增量编译使用同一命令；完整重新编译可添加 `-Rebuild`。
如需其他已安装的工具链/Windows SDK，可传入 `-PlatformToolset` 和
`-WindowsSdkVersion`；其他组合尚未验证。该构建不保证兼容 Windows XP。

输出：

- `win32/snes9x-x64.exe`
- `build-windows/build-x64.log`
- `build-windows/snes9x-win64.zip`（指定 `-Package` 时）

libpng 工程会在其子模块里生成未跟踪的 `pnglibconf.h`，属于正常构建副产物，
不要提交或修改子模块版本指针。

## 验证范围

本地做 GUI 启动检查；游戏模拟、音频、手柄等功能仍需加载合法持有的 ROM
进行测试。此脚本构建的是原生 Windows GUI 前端，不是无界面的 CLI 前端。
