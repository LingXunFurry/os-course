# TESTS

记录各实验的测试输入、预期、实测输出与结论。详细文本日志保存在各自 `qemu-work/<lab>/logs/`（由 `.gitignore` 忽略，本地留存）。

## 测试环境

- 主机 / 容器：Windows x64 + Docker `os-course`（`swr.cn-north-4.myhuaweicloud.com/openeuler-embedded/uniproton:v004`，`sha256:f05285bc51f87ac545ed1f24e7c6196285ae62c837ce7ae4b48c2da866cf85fc`）
- 交叉编译器：`aarch64-none-elf-gcc 10.3.1 20210621`（Arm `10.3-2021.07`），CMake `3.22.0`
- 仿真器：`qemu-system-aarch64 6.2.0 (qemu-6.2.0-110.oe2203sp3)`，参数：`-M virt,gic-version=3 -cpu cortex-a53 -m 128M -smp 1 -nic none -display none -monitor none -serial stdio -device loader,file=<elf>,cpu-num=0`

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
