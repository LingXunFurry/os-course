# Lab 6、7 的 QEMU 对照实验

在 Linux 或 WSL 中运行，需要 Python 3.8+ 和 qemu-system-aarch64。构建使用课程容器的交叉工具链。所有观测代码只写入独立副本，默认的 lab6、lab7 入口和板级源码不变。运行结果以本次串口输出为准。

## 在仓库根目录构建

```bash
cd qemu-work/lab67-tests
mkdir out
docker run --rm --network none --entrypoint /bin/sh \
  -v "$(cd ../.. && pwd):/repo:ro" -v "$PWD/out:/result" \
  swr.cn-north-4.myhuaweicloud.com/openeuler-embedded/uniproton:v004 \
  -ec 'python3 -B /repo/qemu-work/lab67-tests/build.py /tmp/qtest && cp -r /tmp/qtest/artifacts /result/'
```

首次构建用空的 out 目录。需要保留旧数据时换用新目录，并向 show_lab.py 传入 --root 目录名。若已在课程编译环境中，也可直接执行 `python3 build.py /tmp/qtest`，输出路径必须尚不存在。构建结果含 17 份 ELF（其中两份板级 ELF 只用于静态检查）、程序头、哈希与编译日志。

## 在同一目录进行现场演示

```bash
python3 show_lab.py S11
python3 show_lab.py S13
python3 show_lab.py Tick
python3 show_lab.py Lab7
python3 show_lab.py Trace7
python3 show_lab.py S17
```

| 用例 | 观察内容 |
| --- | --- |
| S11 | 交换 30/35 优先级，核对创建、恢复、执行及退出顺序 |
| S13 | 初始计数 0/1 的 P、V 事件及非法句柄和零等待返回码 |
| Tick | 两任务交替、低优先级验收任务启动时机和 SIMD 现场 |
| Lab7 | 原集成程序的四项验收 |
| Trace7 | 在独立副本插入记录点，按用例打印缓冲区操作、六次计数器写回、会合事件和错误码 |
| S17 | 同一探针分别链接课程版与修复版信号量。前者检测到异常时打印 STOP inconsistent，后者应保持就绪并到达 IDLE |

每次启动前按 .elfinfo 校验 SHA-256。默认省略单独的 exit 行，S13 末组只选取两条错误记录。加 --raw 查看完整输出。程序到达预期停止标志后结束 QEMU，未到达时在 4 秒后报错退出。

## 两套环境与统计数据

将同一份 out/artifacts 分别用于带 QEMU 的 Ubuntu 和 openEuler，保留两套结果。以下命令中的前两行分别在对应环境执行，两个新建目录最后放回同一 out 下。编译镜像本身可能没有 QEMU。

```bash
python3 run.py out/artifacts out/Ubuntu
python3 run.py out/artifacts out/openEuler
python3 verify.py out
python3 show_lab.py S18
```

每端执行 36 次启动，其中六组调度配置各五轮，另有六个功能及错误对照用例。stats.csv 每行对应一轮 120 Tick 调度观测。相邻任务编号发生变化记一次交替，计时包含中断与仿真开销。S18 现场运行 rr5、lab6、lab7，对照两端归档的完整镜像哈希和 openEuler 选定串口行。重新编译可能改变调试路径与摘要，不要混用不同批次的 ELF 和日志。
