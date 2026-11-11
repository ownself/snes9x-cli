# Windows x64 Agent CLI 交付与验证摘要

## 产物

- `build-windows/cli/Release/snes9x-cli.exe`：独立控制台程序。
- `build-windows/snes9x-agent-cli-win64.zip`：CLI、许可证和使用文档，不包含游戏数据。
- 原 Windows GUI 构建保留：`win32/snes9x-x64.exe`。

构建：`powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-agent-cli.ps1`。
VS2019 x64 / CMake / C++17；CLI 不需要 DirectX GUI SDK，原 GUI 的依赖见 build-windows-x64.md。

## 实际回归

2026-11-11 本机测试通过：

| 验证 | 命令/证据 |
|---|---|
| CLI Release | CMake build；`build-windows/final-cli-build.log` |
| 原 GUI Release | 原构建脚本；`build-windows/final-gui-build.log` |
| 操作闭环 | `python scripts/test_agent_cli.py --rom ..\retrosfc\SengokuGunyuudenRai.sfc`；integration/results.json |
| 调试能力 | `python scripts/test_agent_debug.py --rom ..\retrosfc\SengokuGunyuudenRai.sfc`；debug-tests/results.json |
| 固定实验重复 | run_experiment.py，定义research/experiments/start-screen-replay.json；experiments/start-screen/manifest.json |
| 首条菜单规则 | `python scripts/research_menu.py --rom ..\retrosfc\SengokuGunyuudenRai.sfc`；menu-validation/manifest.json |
| 合成内存搜索 | `python scripts/test_memory_search.py`；final-search-tests.log |
| 协议异常 | 畸形JSON、非对象、超过1MiB请求、恢复会话和EOF退出；final-protocol-tests.json |
| 代码空白检查 | `git diff --check` |

所有含游戏数据的证据均在被忽略的build-windows中，未提交ROM或转储。未执行Git提交或推送。

## 已验证的首条规则

自军人物列表11项、4个可见行：行号先移动再滚动，到首尾停止，不循环。定位WRAM偏移0x1B28/0x1B29与CPU写入代码0x8CA978/0x8CA992；多轮输入、对照、边界和受控干预验证通过。详情及限制见 `../research/findings/menu-navigation.md`。

## 已知限制

- 当前只验证Windows x64与指定ROM，不能推断所有卡带/特殊芯片兼容。
- CPU监视点不覆盖所有写来源；DMA/HDMA、PPU端口和特殊芯片路径限制见agent-cli-debugger.md。
- 反汇编返回助记符、原始操作数和长度，尚不提供完整寻址模式字符串/静态控制流分析。
- 地址查询为CPU→核心ROM/WRAM/SRAM映射，不提供所有反向镜像，也不泛化所有卡带。
- 状态是自定义CBOR封装，与普通GUI存档不直接互通，跨CLI构建兼容性不保证。
- 指令预算在CPU循环检查，不是进程级超时。自动调用方仍应设置外层超时。
- 长按重复只验证了固定菜单状态下的具体时点，未声称还原全局输入计时公式。
- 未实现现代引擎复刻、游戏改进、MCP和远程服务；本工具不能代替完整逆向工作。
- 保留Snes9x原许可证的非商业限制；游戏、素材及商业使用另需处理相关权利。
