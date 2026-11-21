# Agent CLI 协议与使用（v1）

## 构建与启动

依赖 VS2019 C++ x64、CMake、已初始化的子模块。运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-agent-cli.ps1
.\build-windows\cli\Release\snes9x-cli.exe
```

这是独立无窗口前端，静态复用 libretro 适配，不依赖 RetroArch、DirectX GUI 或音频设备。保留原 GUI 构建脚本。依赖授权见仓库 LICENSE、cli/third_party/nlohmann/LICENSE.MIT 以及 win32/zlib/src/README；Snes9x 存在非商业使用限制。

stdin/stdout 为 UTF-8 JSONL，stderr 为日志。一次请求返回一次响应，串行处理。默认暂停，只有执行命令推进模拟。EOF 正常退出；不自动在 ROM 目录保存 SRAM。

请求格式：`{"id":1,"command":"status"}`。id 可省略或为整数、字符串、null；响应回显 id，包含 ok 和 result/error。错误不退出会话。单行最大 1 MiB；过长行丢弃剩余内容并返回错误。路径相对进程当前目录，支持 Unicode；目录需预先建立。文件输出默认拒绝覆盖，需 `overwrite:true`。核心状态恢复失败不保证事务回滚，应重新加载已知良好状态。

## 命令

| 命令 | 参数与结果 |
|---|---|
| capabilities | 协议、版本、可用命令、物理内存长度、执行上限 |
| status | loaded、frame、paused、画面尺寸、ROM SHA-256、按钮位掩码、区域 |
| rom.load | path；只读加载 32 KiB～16 MiB 文件；清除输入和前端帧缓存；SRAM 初始化为空 |
| emulation.step | frames：0～36000 整数；返回实际执行帧数与时间线 frame |
| emulation.reset | 重置、清除输入与截图缓存，frame=0 |
| input.set | port：1 或 2（默认 1），buttons：按钮名数组；替换该端口全部输入，持续到下次设置；空数组释放 |
| video.capture | path，format：png（默认）或 rgb；返回尺寸与原始 RGB 像素 SHA-256；未生成帧返回 NO_FRAME |
| audio.capture | path、frames（1～3600）、overwrite（默认 false）；按当前输入推进指定模拟帧，导出立体声 16 位 PCM WAV；返回 frame、frames_executed、sample_rate、channels 和 sample_frames。需 capabilities.audio_capture=true |
| state.save / state.load | path；自定义 CBOR 状态封装，包含核心状态、ROM 哈希、配置、输入、帧号及 RGB 帧缓存 |
| config.get | 返回固定/可调选项及策略 |
| config.set | key、value；仅未加载 ROM 时允许。snes9x_region=auto/ntsc/pal，snes9x_overscan=auto/enabled/disabled |
| memory.read | space、offset（默认0）、length（默认剩余长度）；返回字节数组，内联最多65536字节 |
| memory.export | 同上，另加 path；导出原始字节并返回 SHA-256 |
| sram.save / sram.load | path；显式保存/加载卡带 SRAM，加载要求精确长度，不自动保存 |
| quit | 返回响应后退出 |

按钮：B、Y、SELECT、START、UP、DOWN、LEFT、RIGHT、A、X、L、R。位掩码按该顺序占 bit0～11。拒绝相反方向同时按下。按键在推进前设置，核心按其正常输入采样时机读取；不是保证立即写进游戏逻辑。

frame 从加载/重置时的0开始，每完成帧加1；恢复存档会恢复该时间线计数，不代表全进程累计执行量。首期配置固定禁用随机初始化，不开放超频。截图是原始核心输出的 RGB888，逐行无 padding；PNG 为无缩放 RGB，不含桌面或窗口。

物理空间：wram=131072、vram=65536、cgram=512、oam=544、sram 由卡带决定。CGRAM 为每项16位小端字节序，其余以核心物理数组导出。这里不提供有副作用的总线访问。零长度请求合法，越界拒绝。

状态仅用于同一 CLI 构建与配置，不承诺跨版本兼容。普通 Snes9x GUI 存档不能作为本工具 CBOR 封装直接读取。文件头中的格式版本不能代替核心兼容性验证。

## 客户端与集成测试

scripts/agent_client.py 提供同步 Python 客户端。request 返回完整响应，call 遇到错误抛异常；调用方应给整个实验配置进程超时。

```powershell
python scripts/test_agent_cli.py --rom ..\retrosfc\SengokuGunyuudenRai.sfc
```

默认输出在被忽略的 build-windows/integration，含中文路径文件、核心日志和 results.json。测试覆盖 ROM、状态、输入、截图、内存、SRAM 隔离、错误与两组重复实验。没有将 ROM、截图或转储提交为测试夹具。
