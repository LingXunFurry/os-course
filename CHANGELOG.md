# CHANGELOG

记录小组在 QEMU 适配与各实验任务中的源码改动及原因。

## 2026-12-01 — lab8（分页、高地址映射与 MMU/Cache）与 lab10（开启 MMU 的中断驱动 UART Shell）

### lab8（`qemu-work/lab8/src/`）
- **生成 QEMU `virt` 适配副本**：通过 `prepare-qemu-lab.py lab8` 将链接地址（`0x40200000` / `0x40a00000`）、调试串口（`0x09000000`）和 GICv3（`0x08000000`）适配到 QEMU `virt`；同步将 `CMakeLists.txt` 产物输出路径改为 `${CMAKE_BINARY_DIR}`。
- **补充 `mmu_init` 返回码检查与异常打印（`bsp/start.S`、`bsp/prt_exc.c`）**：在 `BL mmu_init` 后增加 `CBNZ x0, OsMmuInitFail`，避免页表/MMU 初始化失败后静默带病进入 `main`；并在 `OsExcHandleEntry()` 输出异常类型与 `ESR/ELR/FAR`。
- **选做：实现 `TTBR1_EL1` 高地址映射并保留早期恒等映射（`bsp/mmu.c`、`include/mmu.h`、`bsp/print.c`、`main.c`）**：
  - 完善 `TCR_EL1` 上下地址区配置（39 位 VA：`T0SZ=25`、`T1SZ=25`、`TG0=4K`、`TG1=4K`、`SH/ORGN/IRGN` 均为 Inner-Shareable WBWA，开启 `TTBR1` 查表）；
  - 保留 `TTBR0_EL1`（`0x40a00000`）早期恒等映射以保证低地址取指与早期串口输出连续，同时独立构建 `TTBR1_EL1`（`0x40a03000`）高地址映射页表（`0xFFFFFF80_40200000` 内核镜像/页表、`0xFFFFFF80_08000000` GIC、`0xFFFFFF80_09000000` UART，共占用 `0x6000` 字节）；
  - 在 `bsp/print.c` 中将串口输出基址抽象为 `OsUartSetTxBase()` / `OsUartGetTxBase()`，在 `OsMmuPrintVerifyInfo()` 中完成高低地址 10 条 `AT S1E1R` 硬件转换与指令别名读核验后，将串口通道由低地址 `0x09000000` 切换至高地址 `0xFFFFFF8009000000` 并继续运行双任务信号量演示。

### lab10（`qemu-work/lab10/src/`）
- **生成 QEMU `virt` 适配副本并启用 MMU（`bsp/start.S`、`bsp/prt_exc.c`、`CMakeLists.txt`）**：
  - 通过 `prepare-qemu-lab.py lab10` 重定向调试与交互串口至 QEMU PL011（`0x09000000`，`24 MHz`，中断号 `33`），调整 `hwi_init.c` 中 GICD SPI 索引并更新 `CMakeLists.txt` 产物路径为 `${CMAKE_BINARY_DIR}`；
  - 核对 `g_mem_map_info` 已完整覆盖镜像/栈/页表（`0x40200000`）、GIC（`0x08000000`）和 PL011（`0x09000000`）后，取消 `start.S` 中 `BL mmu_init` 注释并增加 `CBNZ x0, OsMmuInitFail` 检查，使 Shell 在 MMU 与 Cache 开启状态下运行；开启 `OsExcHandleEntry()` 异常诊断输出。
- **修正初始化顺序、返回值与 64 位 Tick 显示（`bsp/pl011.c`、`kernel/shell/shmsg.c`、`kernel/tick/prt_tick.c`、`main.c`）**：
  - `PRT_UartInterruptInit()` 改为先创建信号量 `sem_uart_rx` 并清零统计、再清除 `UART_ICR` 并使能中断，确保中断触发前依赖对象已就绪；
  - `ShellTaskInit()` 末尾补充 `return OS_OK;`，并在 `main.c` 对 `OsHwiInit`/`OsTskInit`/`OsSemInit`/`PRT_UartInterruptInit`/`ShellTaskInit` 增加返回码检查；
  - `OsDisplayCurTick()` 由 `%d` 修正为 `%lu` + `(unsigned long)`，避免 64 位 Tick 计数高位截断。
- **修复中断接收竞态与环形队列一致性（`bsp/pl011.c`、`include/pl011.h`）**：
  - 将 `OsUartRxHandle()` 中的 `UART_ICR` 清除移至读取 `UART_DR` 循环之前，消除高速突发输入时排空后误清刚到达字符中断导致接收卡死的竞态；
  - 增加环形缓冲区满检测（`nextOffset == shellBufReadOffset`），队列满时丢弃新字符、累加 `g_uartRxOverflow` 且不调用 `PRT_SemPost`，保证缓冲数据与信号量计数一致。
- **完善 Shell 解析与输入边界（`kernel/shell/shmsg.c`）**：
  - 将命令匹配改为完整字符串精确匹配（修复 `topxxx` 误触发 `top`），对未知命令输出提示，空行直接恢复提示符；
  - 兼容 CR（`\r`）、LF（`\n`）与 CRLF（`\r\n` 去重，避免残留 `\n` 污染下一条命令），支持 `\b`/`0x7F` 退格行编辑，并过滤终端方向键等 ANSI ESC/CSI 控制序列；
  - 增加 `SHELL_SHOW_MAX_LEN=272`（有效命令上限 271 字符）边界保护与超长拒绝策略，防止栈数组 `cmd[]` 越界；
  - 在基线命令 `top`、`tick` 之外，新增扩展命令 `help`（命令说明）、`rxstat`（查询 UART 接收溢出计数）与 `mmu`（查询 `SCTLR_EL1`/`TTBR0_EL1`/`TCR_EL1` 运行状态）。

## 2026-11-28 — lab6 与 lab7

- 通过 `prepare-qemu-lab.py` 生成两个实验的 QEMU 副本，沿用 Lab5 的 GICv3、PL011 和链接地址。构建产物写入调用方指定的 CMake 构建目录。
- Lab6 在 Tick 到期时将当前任务移至就绪队列尾部，同优先级任务以 5 个 Tick 为一轮。优先级仍由原调度器决定。IRQ 返回前保存当前任务的通用寄存器和 FP/SIMD 上下文。
- Lab7 验证有界生产者消费者、计数器互斥和双任务会合。信号量计数为零且请求有限等待时，在修改就绪队列前返回不支持。

## 2026-11-28 — lab5（GIC、定时器与 Tick）

- **生成 QEMU `virt` 适配副本（`qemu-work/lab5/src/`）**：
  - 使用 `prepare-qemu-lab.py lab5` 将板级链接地址（`0x29000000` / `0x29800000`）适配为 QEMU `virt` 内存地址（`0x40200000` / `0x40a00000`）；
  - 将调试串口基址（`0xC4010000`）适配为 QEMU `virt` PL011（`0x09000000`）并以 `volatile U32` 写入；
  - 将 `include/cpu_config.h` 中 GICv3 基址与步长适配为 QEMU `virt`（`OS_GIC_BASE_ADDR=0x08000000ULL`、`OS_GICR_OFFSET=0x000a0000U`、`OS_GICR_STRIDE=0x20000U`）。
- **修正 `PRT_TickGetCount()` 变量宽度并核验格式化器（`qemu-work/lab5/src/main.c`）**：
  - `PRT_TickGetCount()` 返回 `U64`（`unsigned long long`），原 `main.c` 使用 `U32` 接收会截断高 32 位，已改为 `U64 tick`；
  - 核查 `bsp/vsnprintf_s.c` 发现未开启 `RT_KPRINTF_USING_LONGLONG`，不支持 `%llu`，但原生支持 `%lu`（`va_arg(args, unsigned long)`），且 AArch64 LP64 下 `sizeof(unsigned long) == 8`，因此采用 `%lu` 与 `(unsigned long)` 完整输出 64 位计数值；
  - 移除被局部变量遮蔽的未用全局变量 `U64 delay_time`。
- **补充硬件频率输出、单调性检查与独立硬件计数器基准（`qemu-work/lab5/src/main.c`）**：
  - 启动时打印 `CNTFRQ_EL0`、`OS_TICK_PER_SECOND` 与 `cycle = g_timerFrequency / OS_TICK_PER_SECOND`；
  - 10 次忙等待采样同步输出独立物理计数器 `CNTPCT_EL0` 并执行不回退检查（`sample monotonic check`）；
  - 新增 500 ms 独立 `CNTPCT_EL0` 受控计量窗口（窗口内无串口输出干扰），统计 `delta_tick`、`delta_cnt`、`elapsed_us` 及 `measured_hz`。
- **支持受控 Tick 频率对照构建（`qemu-work/lab5/src/include/prt_config.h`、`qemu-work/lab5/src/CMakeLists.txt`）**：
  - 为 `OS_TICK_PER_SECOND` 增加 `#ifndef` 保护（默认仍为 `1000`）；
  - `CMakeLists.txt` 将产物路径改为 `${CMAKE_BINARY_DIR}` 并支持可选 `-DOS_TICK_PER_SECOND=<Hz>`，确保受控对照实验在源码零改动条件下仅改变 Tick 频率。
- **更新 `README.md`**：将阶段检查点更新至 `lab5`，补充 `lab5` 验收输出与受控对照构建说明。

## 2026-11-28 — lab1 / lab2 / lab4（阶段检查点）

- 合并 PR #1（`744fcc4`）：完成 `qemu-work/lab1`、`lab2`、`lab4` 的 QEMU 适配与验收用例。

## 2026-11-27 — 仓库初始化与 QEMU 适配脚本

- 提交 `6f231e6`：新增 `.gitignore`、`prepare-qemu-lab.py` 及团队快速开始文档。
