# Agent CLI：M0 技术方案

## 决策

新增 `cli/CMakeLists.txt` 与独立控制台程序，将现有 libretro 适配层静态编译进程序，而不是依赖 RetroArch 或动态加载第三方核心。其初始化/输入/帧缓冲/音频回调已经覆盖无窗口前端的大部分工作。原 GUI 工程及默认工具链不变。CLI 使用 VS 2019 x64、C++17 与独立的 build-windows/cli 目录。

源码基线为 1bcc369e。2026-11-11 已重新执行 scripts/build-windows-x64.ps1，退出码 0；GUI 基线日志为本地 build-windows/m0-gui-baseline.log。

## 源码与生命周期

| 功能 | 位置与接口 |
|---|---|
| 初始化 | libretro/libretro.cpp 的 retro_init：Memory.Init、S9xInitAPU、S9xInitSound、S9xGraphicsInit、控制器映射 |
| 环境 | retro_set_environment：提供日志、目录、像素格式、受支持配置和音视频状态回调 |
| 加载 | retro_load_game：通过内存加载 ROM；文件读取由 CLI 使用 Windows Unicode 路径完成 |
| 推进 | retro_run → report_buttons → S9xMainLoop；cpuexec.cpp 在 SCAN_KEYS_FLAG 边界返回 |
| 输入 | retro_set_input_state / retro_set_input_poll，两个普通手柄端口 |
| 图像 | S9xDeinitUpdate → video_cb；复制帧缓冲，按 pitch 转为原始 RGB，不桌面截屏 |
| 音频 | audio_batch_cb 消耗模拟产生的样本，无系统音频设备；启用音频模拟 |
| 存档 | retro_serialize / retro_unserialize → S9xFreezeGameMem / S9xUnfreezeGameMem |
| 内存 | Memory.RAM、Memory.VRAM、Memory.SRAM；PPU.CGDATA、PPU.OAMData 需明确转换为字节表示 |
| 清理 | retro_unload_game、retro_deinit；保证只对成功初始化的生命周期执行一次 |
| SRAM | libretro 自动保存为空操作；CLI 显式管理文件与隔离目录，不对 ROM 同目录自动写入 |

核心存档不保证覆盖前端缓存、输入、计数器；CLI 状态封装必须保存这些元数据与 ROM 身份。截图在恢复瞬间的正确性也要单独测试，不得通过额外运行一帧伪造恢复。

## 调试接入

- cpuexec.cpp：中断处理后、取指前插入 CLI 专属条件编译 hook，处理执行断点、指令预算、轨迹与停止。停在完整指令边界；退出时保持 S9xPackStatus 的语义。
- getset.h：S9xSetByte 与 S9xSetWord 均有直接写内存的快路径，不能只监视 S9xSetByte。监视 CPU 总线写入要同时覆盖两条路径并区分来源。
- dma.cpp / ppu.cpp：DMA/HDMA 和寄存器端口可能绕过普通 RAM 写函数。首轮 CPU 监视点明确不保证覆盖这些路径，不宣称全写覆盖。
- debug.cpp：检查既有反汇编表与调试接口是否可复用，避免完整启用上游交互式 DEBUGGER 所引入的前端依赖。
- memmap.cpp / memmap.h：依据 Memory.Map 和实际 ROM 指针判断映射；拒绝硬件寄存器的普通无副作用读取。
- 调试 hooks 仅在新目标中启用，不增加默认 GUI 的逐指令开销。无条件预算保护仍用于 CLI 自动化。

## 依赖和许可证

- 核心与 libretro 适配继续遵守仓库 LICENSE：非商业使用与分发限制，保留版权和许可证；本工具的开发不赋予游戏或素材的再分发权，也不意味着可直接用于商业产品。
- 构建源列表参考 libretro/Makefile.common，不引入 Qt、Vulkan、DirectX GUI 依赖。
- JSON 拟使用固定版本 nlohmann/json（MIT，随代码保存许可证），不自行编写不完整 JSON 解析器。
- PNG 拟复用仓库 zlib 源码实现 RGB PNG 编码（显式 chunk/CRC/压缩），无需系统图形或屏幕 API。所有新增文件保留依赖许可。
- 其余音频/滤镜随原核心构建并遵循原有文件许可，不改变原有授权。

## 风险与验证

retro_run 以完整帧运行为常态；未来调试提前返回必须区分“完成一帧”与“暂停在帧中”，不能每次调用直接计帧。帧中恢复输入和重复断点略过语义需要专门测试。

libretro 的部分目录接口默认 ROM 目录；CLI 不开启自动 SRAM/补丁保存，控制其他文件副作用。日志使用 stderr；检查核心 printf 分支以免污染 stdout。ROM 先以 Unicode 文件接口读取到内存，限制文件大小并校验最小长度，规避加载器对过短数据访问。

M1 先实现加载、状态、单帧循环和错误协议；M2 补齐文件与前端状态封装；M3 用固定实验测确定性；M4 才接入指令级调试。每阶段保留实际测试输出。
