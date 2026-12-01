# CHANGELOG

记录小组在 QEMU 适配与各实验任务中的源码改动及原因。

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
