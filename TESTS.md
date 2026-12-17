# TESTS

记录各实验的测试输入、预期、实测输出与结论。详细文本日志保存在各自 `qemu-work/<lab>/logs/`（由 `.gitignore` 忽略，本地留存）。

Lab 6、7 的[扩展实验与复现步骤](qemu-work/lab67-tests/README.md)包含任务状态、时间片轮转、信号量同步及修复前后的队列对照。

## 测试环境

- 主机 / 容器：Windows x64 + Docker `os-course`（`swr.cn-north-4.myhuaweicloud.com/openeuler-embedded/uniproton:v004`，`sha256:f05285bc51f87ac545ed1f24e7c6196285ae62c837ce7ae4b48c2da866cf85fc`）
- 交叉编译器：`aarch64-none-elf-gcc 10.3.1 20210621`（Arm `10.3-2021.07`），CMake `3.22.0`
- 仿真器：`qemu-system-aarch64 6.2.0 (qemu-6.2.0-110.oe2203sp3)`，参数：`-M virt,gic-version=3 -cpu cortex-a53 -m 128M -smp 1 -nic none -display none -monitor none -serial stdio -device loader,file=<elf>,cpu-num=0`

## lab8：分页、地址属性、MMU/Cache 与高地址映射（`TTBR1_EL1`）

| 用例 | 输入 / 条件 | 预期 | 实际输出 | 结论 |
| :--- | :--- | :--- | :--- | :---: |
| L8-01 交叉编译与静态产物检查 | `cmake -S src -B build && cmake --build build --verbose` | 零警告生成 ELF64 AArch64，入口 `0x40200000` | 零警告；`miniEuler.elf` SHA-256 `ffd454f4...786`；入口 `0x40200000` | PASS |
| L8-02 双区 MMU 寄存器与页表布局 | QEMU 运行 3 s，打印 `SCTLR_EL1`/`TTBR0_EL1`/`TTBR1_EL1`/`TCR_EL1`/`MAIR_EL1` 与双表映射 | `M=1, C=1, I=1`；`T0SZ=T1SZ=25`（39 位 VA）；`TTBR0=0x40a00000`、`TTBR1=0x40a03000`；六段均映射为 L2 2 MiB Block | `SCTLR_EL1=0x00c5183d`，`TTBR0_EL1=0x40a00000`，`TTBR1_EL1=0x40a03000`，`TCR_EL1=0x00000000b5193519`，`MAIR_EL1=0xff440c0400`；页表池使用 `0x6000` 字节；低/高地址镜像（`0x711`）、GIC（`0x401`）、UART（`0x401`）均为 `type=1` | PASS |
| L8-03 高低地址 `AT S1E1R` 与高地址串口切换 | 对低地址与 `0xffffff80...` 高地址共 10 个 VA 执行 `AT S1E1R`，读取指令别名，并切换串口输出至 `0xffffff8009000000` | 10 条翻译均 `F=0`、属性一致、高低地址指令字匹配、切换后任务通过高地址串口正常输出 | 10 条翻译全部 `F=0`（普通内存 `ATTR=0xff, SH=3`，设备内存 `ATTR=0x00, SH=0`）；`insn@low=0xa9ba7bf3 == insn@high`；串口切换 `0x09000000 (TTBR0) -> 0xffffff8009000000 (TTBR1)` 后任务与 `IDLE` 正常输出，`[L8-CHECK] ... -> PASS` | PASS |
| L8-04 GDB 双页表内存核验 | `-S -s` 启动并在 `main` 断点读取 `TTBR0`（`0x40a00000`）与 `TTBR1`（`0x40a03000`）L1/L2 内存 | 两套 L1 各自指向对应 L2，L2 块描述符与物理地址一致 | `0x40a00000`: `0x40a02003, 0x40a01003`；`0x40a03000`: `0x40a05003, 0x40a04003`；`0x40a01000+8` / `0x40a04000+8`: `0x40200711..0x41000711`；`0x40a02240` / `0x40a05240`: `0x09000401` | PASS |

## lab10：开启 MMU 的中断驱动 UART Shell

- 基线对照现象（`logs/qemu_baseline.txt`）：启动后输出 `miniEuler #`，`top` 与两次 `tick`（`1641 -> 2366`）可执行，但输入 `topxxx` 被误当作 `top` 执行，且基线 `BL mmu_init` 被注释。
- 完善后构建产物：`miniEuler.elf` SHA-256 `23597e07...ee5f`，入口 `0x40200000`；以下 17 项交互与 MMU 验证测试记录于 `qemu-work/lab10/logs/qemu_tests.txt`：

| 用例 | 输入 / 条件 | 预期 | 实际输出 | 结论 |
| :--- | :--- | :--- | :--- | :---: |
| L10-01 基线 `top`、`tick` 与 `mmu` 状态 | 依次输入 `top\r`、`tick\r`、`tick\r`、`mmu\r` | 显示就绪任务表、Tick 单调递增，且确认 Shell 在 MMU 开启下运行 | `top` 输出 PID 1(63,4096) 与 PID 0(9,4096)；`tick` 输出 `1453 -> 2013`；`mmu` 输出 `SCTLR_EL1=0x00c5183d (M=1, C=1, I=1) TTBR0=0x40a00000 TCR=0x0000000080003520` | PASS |
| L10-02 精确匹配与空行 | 输入 `topxxx\r` 与空行 `\r` | `topxxx` 不误触发 `top` 并提示未知命令；空行恢复提示符 | `topxxx` 输出 `Unknown command: topxxx`；空行直接换出 `miniEuler #` | PASS |
| L10-03 CR/LF/CRLF、退格与方向键过滤 | 输入 `tick\r\n`、`top\r\n`、`help\n`、`toq\bx\x7fp\r`、`\x1b[A\x1b[Btop\r` | CRLF 不污染下条命令；纯 LF 可触发；退格后执行 `top`；方向键 ESC 序列不污染命令 | `tick` (`4247`)、`top`、`help` 均正常；`toq\bx\x7fp` 与 `\x1b[A\x1b[Btop` 均干净执行 `top` | PASS |
| L10-04 长度边界（1 / 271 / 272） | 分别输入 `a\r`、271 个 `b`+`\r`、272 个 `c`+`\r` | 1 与 271 字符正常接收并判未知命令；272 字符触发超长保护且不溢出 | `a` -> `Unknown command: a`；271 个 `b` -> `Unknown command: bbb...`；272 个 `c` -> `Command too long (max 271 chars), ignored.` | PASS |
| L10-05 突发输入与缓冲一致性 | 无间隔写入 400 个 `d`+`\r`，随后输入 `rxstat\r` 与 `tick\r` | 不死机、不丢中断、缓冲区与信号量计数保持一致 | 输出 `Command too long (max 271 chars), ignored.`；`rxstat` 输出 `UART RX ring overflow: 0`；后续 `tick` 正常返回 `12414` | PASS |

## Lab6 与 Lab7（任务调度与信号量）

编译使用相同的课程镜像和工具链。运行使用 WSL Ubuntu 22.04 的 QEMU 6.2.0，机型参数与上文相同。每次运行在两个实验分别进入 `IDLE` 后由外部超时结束。

| 用例 | 条件与检查 | 实测结果 |
| --- | --- | --- |
| L6-01 时间片轮转 | 两个优先级为 30 的 CPU 密集任务各记录三次运行，不主动让出处理器 | 任务顺序 `1, 2, 1, 2, 1, 2`，一次运行的 Tick 为 `0, 5, 10, 15, 20, 25`，PASS |
| L6-02 优先级 | 优先级为 35 的验收任务检查两个优先级为 30 的任务是否均已结束 | 两者结束后才运行验收任务，PASS |
| L6-03 SIMD 上下文 | 两个任务在同一 SIMD 寄存器中写入不同值，经过定时器切换后读回 | 两个任务均读回各自原值，PASS |
| L7-01 有界生产者消费者 | 容量为 2，生产者先遇到满队列而阻塞。消费者检查取出顺序 | 按序生产和消费各 6 项，PASS |
| L7-02 计数器互斥 | 两个同优先级任务竞争初值为 1 的信号量，各递增计数器 3 次 | 观察到竞争，同一时刻只有一个任务进入临界区，计数为 6，PASS |
| L7-03 双任务会合 | 第一个任务发布自身到达后等待第二个。两者都只在对方到达后继续 | 第一个任务等待，第二个到达后两者通过，PASS |
| L7-04 等待错误路径 | 生产者在计数为 0 的信号量上测试非阻塞和有限等待，然后继续生产 | 分别返回 `OS_ERRNO_SEM_UNAVAILABLE` 和 `OS_ERRNO_SEM_FUNC_NOT_SUPPORT`，后续生产正常，PASS |

## lab5：GIC、定时器与 Tick

| 用例 | 输入 / 条件 | 预期 | 实际输出 | 结论 |
| :--- | :--- | :--- | :--- | :---: |
| L5-01 交叉编译与静态产物检查 | 默认配置 `OS_TICK_PER_SECOND=1000`：`cmake -S src -B build && cmake --build build --verbose -j 2` | 零警告生成 `miniEuler.elf`/`miniEuler.bin`，ELF64 AArch64 入口 `0x40200000`，`main` 以 64 位寄存器处理 `PRT_TickGetCount()` 返回值 | 零警告；`miniEuler.elf` SHA-256 `25c22f86...9ae3`；入口 `0x40200000`；`OsVectorTable=0x40204000`、`g_uniTicks=0x40225678`(8B)；反汇编确认 `mov x19, x0` / `mov x2, x0` / `ccmp x0, x25` 全程 64 位 | PASS |
| L5-02 基线 1000 Hz 采样与 500 ms 硬件窗口 | `OS_TICK_PER_SECOND=1000`，`cycle=62500`，QEMU 运行 3 s | 打印 `CNTFRQ_EL0`、`cycle`；10 次采样单调不回退；500 ms 独立 `CNTPCT_EL0` 窗口 `delta_tick` 接近但不必等于 500 | `CNTFRQ_EL0=62500000 Hz, cycle=62500`；10 次采样 `2, 5, 8, 11, 14, 17, 20, 24, 27, 30`（`monotonic check: PASS`）；500 ms 窗口 `delta_cnt=31250000` (`500000 us`)，`delta_tick=476` (`33 -> 509`)，`measured_hz=952.0` | PASS |
| L5-03 受控对照 500 Hz | 仅改 `-DOS_TICK_PER_SECOND=500`（`cycle=125000`），其余源码与编译参数不变 | 500 ms 窗口 `delta_tick` 约为 1000 Hz 组的一半（~250），相对偏差小于 1000 Hz 组 | `cycle=125000`；10 次采样 `0, 2, 3, 5, 7, 8, 10, 11, 13, 14`（`PASS`）；500 ms 窗口 `delta_cnt=31250000` (`500000 us`)，`delta_tick=241` (`16 -> 257`)，`measured_hz=482.0`（偏差 `-3.6%`） | PASS |
| L5-04 受控对照 200 Hz | 仅改 `-DOS_TICK_PER_SECOND=200`（`cycle=312500`），其余源码与编译参数不变 | 500 ms 窗口 `delta_tick` 约为 1000 Hz 组的 1/5（~100）；忙等待采样可能出现相邻样本相等但不回退 | `cycle=312500`；10 次采样 `0, 1, 1, 2, 3, 3, 4, 5, 5, 6`（`PASS`，可见相邻相等样本）；500 ms 窗口 `delta_cnt=31250002` (`500000 us`)，`delta_tick=97` (`7 -> 104`)，`measured_hz=193.9`（偏差 `-3.0%`） | PASS |

### 实测偏差分析（lab5）

1. 三组实验的 `delta_cnt` 均为 `31250000 ~ 31250002`（误差 ≤ 32 ns），说明独立硬件物理计数器 `CNTPCT_EL0` 计时基准稳定。
2. 实测 Tick 频率均略低于名义配置（`-4.8%` @ 1000 Hz、`-3.6%` @ 500 Hz、`-3.0%` @ 200 Hz），原因是 `OsTickDispatcher()` 使用相对倒计时寄存器 `CNTP_TVAL_EL0` 重装（而非累加绝对比较值 `CNTP_CVAL_EL0`），中断响应、现场保存、关/开定时器和 QEMU TCG 定时器调度开销会累积进每个 Tick 周期；频率越低，单次固定开销占比越小，因此相对偏差单调收窄。
