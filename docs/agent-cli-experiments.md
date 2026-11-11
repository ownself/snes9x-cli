# 可重复实验与内存定位

## 输入重放与证据

```powershell
python scripts/run_experiment.py --rom ..\retrosfc\SengokuGunyuudenRai.sfc --definition research/experiments/start-screen-replay.json --output build-windows/experiments/start-screen
```

定义文件 setup 是初始输入序列，branches 是从同一存档开始的实验分支。每段 frames 是完整推进的帧数，buttons/buttons2 为两个端口的全部按键，省略表示释放。每段开始时设置输入，结束后下段替换；整个序列结束释放两个端口。每段/整段序列上限36000帧，最多16分支，每分支重复两次。

运行器自动保存：

- 起点状态与 WRAM；
- 每个分支两次运行的 RGB888、PNG、WRAM 与逐字节差分；
- manifest：ROM/EXE/定义/存档和输出哈希、核心提交、工作区状态、能力与配置、完整输入、停止原因、状态及比较结论。

直接比较 RGB 和 WRAM 文件字节，不仅依赖 PNG 的编码结果。即使发生异常也尽量保存 manifest 和现有证据；结果不一致时退出失败，不宣称确定性。运行器不负责超时终止失控子进程，调用方应设置整个实验的进程超时；CLI 执行命令本身有帧预算。

当前目标 ROM 启动后180帧作为起点，按START与无输入对照各重复两次，已通过一致性测试。本实验仅证明所测场景可重复，不代表已发现游戏规则，也不证明所有核心或游戏状态均确定。

## 快照筛选

```powershell
python scripts/memory_search.py before.wram after.wram --width 2 --endian little --relation increased --output candidates.json
python scripts/memory_search.py next-before.wram next-after.wram --width 2 --relation delta --delta 10 --candidates candidates.json --output narrowed.json
```

支持1/2/3/4字节、大小端、有符号数、步长，以及 changed/unchanged/increased/decreased/equal/delta。equal 使用 --value，delta 使用 --delta；delta 为数学差，不做模整数回绕。默认逐字节滑动扫描，可以用 --stride 2 等设置对齐。--candidates 使用上轮结果的地址集合进行交集收敛；调用者须保持空间和字段解释一致。

筛选器比较原始物理内存，不通过CPU总线读取寄存器。它无法自动识别BCD、压缩数据、编码字段或确认业务意义。对照实验用于排除光标、动画、帧计时器等噪声。下一步需通过写监视点和代码上下文验证候选。

所有含游戏数据的输出放在 build-windows 或其他被忽略的本地目录；只提交不含游戏内容的实验定义、工具和结论索引。
