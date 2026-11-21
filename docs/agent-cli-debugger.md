# CLI 调试协议与验证

这些接口仅编译进 CLI（SNES9X_AGENT_DEBUG），原 GUI 无逐指令 hook。默认 emulation.step 不启用断点/跟踪；需要调试时使用 debug.run。

## 命令

### debug.registers

返回 CPU 的24位 pc、a/x/y/s/d/db、p，以及布尔 e/m/x_flag。寄存器数值按核心16位字段返回，解释时结合宽度位。返回前打包核心缓存状态。

### debug.configure

可选字段：

```json
{"id":1,"command":"debug.configure","breakpoints":[8684113],"watch":{"start":0,"end":16777215},"trace":true,"trace_limit":256,"trace_start":0,"trace_end":16777215,"condition":null}
```

- breakpoints：替换CPU执行断点集合，最多256个24位总线地址；空数组清除。
- watch：单个CPU写地址闭区间；null禁用。总线地址并非WRAM偏移，镜像地址不会自动等同。可先广范围捕获，再收窄。
- wram_watch：独立的单个物理 WRAM offset 闭区间 `{ "start":16370,"end":16373 }`（3FF2..3FF5），两端均必填且限 0..131071，start≤end。null 禁用，省略保持；无效配置整体不提交。与旧 watch 共存，不将总线地址当作物理 offset。
- trace：是否记录执行前寄存器、指令字节、助记符、长度和原始操作数字段。
- trace_limit：1..10000。使用环形缓存保存最近N条，覆盖旧条目，不无限输出。
- trace_start/end：按执行PC过滤的闭区间。
- condition：安全映射的单字节相等条件 `{ "address": 8323328, "value": 1 }`；null禁用。

省略字段保持原配置。配置不写入即时存档；恢复存档保留断点配置，但清除临时命中、轨迹和断点略过状态。

### debug.run

max_frames：1..36000（默认60），max_instructions：1..10000000（默认1000000）。在正常CPU指令边界检查条件、断点和预算。返回 stop_reason、hit、frames_executed、instructions_executed、budget_ticks_used、寄存器、frame 和有界 trace。

停止原因：breakpoint / write_watchpoint / memory_condition / instruction_budget / frame_budget / core_halted。

- 执行断点：在取指前暂停；中断处理已先发生。继续同一断点时仅略过一次当前PC，防止永久卡住；恢复存档后不略过。
- 写监视点：记录实际写入前旧值和将写入的新值，但在当前完整指令结束后的下一次调试检查暂停。hit.instruction_pc 是写入指令，响应寄存器PC通常是下一条指令；多字节/多次写只记录首个匹配事件。
- 帧中暂停不算完成一帧，frame仅在核心设置SCAN_KEYS_FLAG时增加。下一次 emulation.step 会先完成当前帧剩余部分。
- 指令预算包含等待中断循环的保护tick，因此同时报告budget_ticks_used和实际非等待指令数；不把等待tick伪称指令。
- 环形轨迹包含被监视写入的指令执行前上下文，不记录写入后的新状态；新状态由最终寄存器和内存查询获得。

### 物理 WRAM 命中事件

`capabilities` 的 `physical_wram_watch:true` 表示支持本扩展（版本 0.3.0，protocol_version 仍为 1）。配置响应返回 `wram_watch:null` 或当前范围。

物理命中仍返回 `stop_reason:"write_watchpoint"`，hit 字段为：

- `space:"wram"`、`offset`、写前 `old`、该次 byte `new`；old==new 也命中。
- `source:"cpu"|"dma"|"hdma"`（嵌套时 HDMA 优先），`path:"direct"|"wram_port"`，DMA/HDMA 有 `channel`。
- `bus_address`：直接写实际 A-bus 地址（含镜像）；CPU 端口写保留 bank，DMA/HDMA 端口写为实际 B-bus 0x2180。无法得到真实 bus 时为 null，不用 `7E0000+offset` 伪造。端口路径另有 `port_address:8576`。
- `instruction_pc`：CPU 写指令或同步 DMA 发起指令；HDMA/中断等异步事件为 null，`context_pc` 仅为捕获时 PC。`pc_kind` 为 instruction 或 event_context；后者不是数据生产者 PC。不会追踪历史数据流生产者。
- `timing:"captured_before_write_stopped_at_next_debug_check"`：写前采样，完整执行当前指令/DMA/HDMA 后到现有检查点停止，**不是逐 byte 暂停**。检查点前可能还有 NMI/IRQ/帧收尾副作用。

全局仅锁存首个命中，同指令/同批 DMA 后续命中不覆盖；停止后内存不一定等于 hit.new。两个 watch 同时匹配 CPU 直写时旧 bus watch 优先，保留原事件格式；物理 watch 才覆盖的端口/DMA 不受旧 watch 限制。恢复存档/reset 清临时上下文，保留 watch 配置，不改 CBOR 格式。

### debug.disassemble

address（默认当前PC）、count：0..256（默认1）、m/x_flag/e（默认当前CPU状态）。返回每条指令的地址、mnemonic、bytes、length、operand_raw和宽度状态。operand_raw 是小端组合的指令操作数字节，**不是已求值的有效地址**，目前不输出完整寻址模式格式字符串。

使用核心四套操作码长度表与来自debug.cpp的助记符表。线性解码沿同一程序bank推进，遇REP/SEP更新宽度；遇PLP/RTI/XCE立即结束，因为后续状态不能仅凭字节确定。不会模拟分支或跟随调用；非当前PC的起始宽度应由调用者提供，不能把默认宽度误当静态分析结论。

### address.resolve

address：24位CPU地址。根据当前Memory.Map返回rom/wram/sram空间与偏移；硬件寄存器或未支持映射拒绝。ROM offset 为核心ROM缓冲偏移；仅无文件头、未打补丁的普通ROM可直接作为文件偏移，本目标ROM符合该前提。当前没有反向ROM偏移→所有镜像地址查询，也不支持所有特殊卡带映射。

### memory.write

仅允许 space=wram/sram，offset和bytes（0..255数组），最大65536字节。返回修改前后数据与intervention=true。直接修改物理数据，不走总线，不推进周期，不修改原ROM；研究脚本必须记录这类干预。

## 覆盖与限制

旧 bus watch 捕获S9xSetByte和直接内存快路径S9xSetWord；对安全物理映射读取旧值。明确排除DMA/HDMA、PPU端口内部写、特殊芯片及特殊SRAM word路径、其他绕过入口的写入。不提供总线副作用读写命令。不因未捕获到事件而声称目标内存没有变化。

物理 wram_watch 覆盖普通 CPU 直接 WRAM 写、WriteMap 镜像、word 快/拆分路径及其 byte 顺序、公共 REGISTER_2180 store、正向 DMA/HDMA 端口目标与反向 DMA/HDMA 的 WRAM 目标。非法 WRAM→2180 冲突禁写不应命中。没有逐个修改 DMA case。

不覆盖 reset memset、state restore memcpy、memory.write 干预、cheat 的 S9xSetByteFree、宿主裸指针或特殊协处理器私有写入口。不因未命中推断 WRAM 没变化；不承诺四坐标在同批传输中的完整生命周期。关闭物理 watch 时 callback 首判断退出，不读取目的 byte 或构造 JSON；GUI 不定义该宏，无新增 callback 链接依赖。

当前预算在CPU循环检查；不能打断单条指令、内部DMA循环或硬件事件处理。需要由调用方设置进程级超时作为故障保护。目标游戏无特殊协处理器，未验证其他芯片的调试覆盖。

## 已执行验证

```powershell
python scripts/test_agent_debug.py --rom ..\retrosfc\SengokuGunyuudenRai.sfc
```

证据在本地 build-windows/debug-tests/results.json：

- 当前PC与ROM映射字节匹配，执行断点在执行0条指令时命中，继续可推进。
- 同一存档两次捕获相同真实CPU WRAM写入；通过实际总线映射检查新值。
- trace_limit上限及instruction_budget、frame_budget停止原因。
- 单字节内存条件命中与受控写入。
- 自生成WRAM指令夹具验证M/X四组合、E覆盖和REP/SEP长度传播，不修改ROM。
- 同期GUI回归构建通过，日志build-windows/m4-gui-regression.log；重复实验继续通过。

这验证的是调试机制，不是游戏业务规则。首条游戏规则研究需用户确认具体对象后另行执行。


## 物理 watch 可重复验证

```powershell
cmake -S cli -B build-windows/cli-wram-watch -G "Visual Studio 16 2019" -A x64
cmake --build build-windows/cli-wram-watch --config Release -j 4
python scripts/test_wram_watch.py --exe build-windows/cli-wram-watch/Release/snes9x-cli.exe --out build-windows/wram-watch-tests-final
python scripts/test_agent_debug.py --rom ../retrosfc/SengokuGunyuudenRai.sfc --exe build-windows/cli-wram-watch/Release/snes9x-cli.exe --out build-windows/wram-watch-legacy-final
```

合成测试独立生成无版权 64KiB LoROM，不修改用户 ROM/旧存档；反向 HDMA 表使用明确标记的 WRAM 干预。它们验证机制，不是自然业务证据。HDMA 在 vblank 启用，使下一帧初始化表；不能在可见行中途启用后假设当前表地址已初始化。64KiB 是为满足既有 libretro 加载器的 FFC0 头探测前提。

已通过 CPU 直写/镜像、word 首 byte/高 byte/WRITE_10/cross-block、端点、同值写、2180及指针回绕、正反 DMA/HDMA、首命中后 DMA 剩余 byte 完成、非法范围配置原子性/省略保持/null 清除。尚未专门运行间接 HDMA、DMA 中嵌套 HDMA、IRQ/NMI 栈写、WRAP_PAGE/BANK 分支或特殊芯片场景，不将其标作测试通过。
