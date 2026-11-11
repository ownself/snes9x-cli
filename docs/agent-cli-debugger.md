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

### debug.disassemble

address（默认当前PC）、count：0..256（默认1）、m/x_flag/e（默认当前CPU状态）。返回每条指令的地址、mnemonic、bytes、length、operand_raw和宽度状态。operand_raw 是小端组合的指令操作数字节，**不是已求值的有效地址**，目前不输出完整寻址模式格式字符串。

使用核心四套操作码长度表与来自debug.cpp的助记符表。线性解码沿同一程序bank推进，遇REP/SEP更新宽度；遇PLP/RTI/XCE立即结束，因为后续状态不能仅凭字节确定。不会模拟分支或跟随调用；非当前PC的起始宽度应由调用者提供，不能把默认宽度误当静态分析结论。

### address.resolve

address：24位CPU地址。根据当前Memory.Map返回rom/wram/sram空间与偏移；硬件寄存器或未支持映射拒绝。ROM offset 为核心ROM缓冲偏移；仅无文件头、未打补丁的普通ROM可直接作为文件偏移，本目标ROM符合该前提。当前没有反向ROM偏移→所有镜像地址查询，也不支持所有特殊卡带映射。

### memory.write

仅允许 space=wram/sram，offset和bytes（0..255数组），最大65536字节。返回修改前后数据与intervention=true。直接修改物理数据，不走总线，不推进周期，不修改原ROM；研究脚本必须记录这类干预。

## 覆盖与限制

CPU写监视捕获S9xSetByte和直接内存快路径S9xSetWord；对安全物理映射读取旧值。明确排除DMA/HDMA、PPU端口内部写、特殊芯片及特殊SRAM word路径、其他绕过入口的写入。不提供总线副作用读写命令。不因未捕获到事件而声称目标内存没有变化。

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
