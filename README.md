# 操作系统课程设计（截至 lab10）

这个分支已完成 QEMU 上的 lab1、lab2、lab4、lab5、lab6、lab7、lab8 和 lab10。仿真源码位于 `qemu-work/`，顶层实验目录存放课程提供的鲲鹏板代码。

| 实验 | 本分支的验收输出 |
| --- | --- |
| lab1 | 启动后打印 AArch64 Bare Metal - LOCAL-TEST |
| lab2 | 四种格式输出为 formats: -7 7 2a miniEuler，长行截断到 511 字节 |
| lab4 | EC=0x15，调用号 1 打印目标字符串，调用号 2 显示未实现 |
| lab5 | 打印 CNTFRQ_EL0=62500000 Hz 与 cycle，10 次 U64 采样单调递增（PASS），500 ms 独立 CNTPCT_EL0 窗口在 1000/500/200 Hz 下实测分别约 952/482/194 Hz |
| lab6 | 两个同优先级任务每 5 个 Tick 轮转，低优先级任务在两者结束后运行，SIMD 上下文检查通过 |
| lab7 | 有界生产者消费者传递 6 项，两个任务互斥更新计数到 6，双任务会合与等待错误路径检查通过 |
| lab8 | 开启 MMU（`SCTLR_EL1=0x00c5183d`、`TCR_EL1=0xb5193519`），实现 `TTBR0_EL1` 恒等映射与 `TTBR1_EL1`（`0xffffff80...`）双页表高地址映射，10 条 `AT S1E1R` 翻译全 PASS，并将串口切换至高地址 `0xffffff8009000000` 正常输出 |
| lab10 | 启用 MMU（`SCTLR_EL1=0x00c5183d`）并运行中断驱动 UART Shell（PL011 `0x09000000` + IRQ 33），支持 `top`/`tick` 及 `help`/`rxstat`/`mmu` 扩展，完成精确匹配、CR/LF/CRLF 去重、退格、ESC 过滤、272 字节边界与突发输入测试 |

## 下载本阶段代码

在 Windows PowerShell 执行：

```powershell
git clone --filter=blob:none --sparse --branch main https://github.com/LingXunFurry/os-course.git os-course
Set-Location -LiteralPath '.\os-course'
git sparse-checkout set lab1 lab2 lab4 lab5 lab6 lab7 qemu-work
```

下一次同步时，在 os-course 目录执行 git pull --ff-only。已有同名目录时，可给克隆目录另取名字。

## 启动这个目录的容器

先开启 Docker Desktop。第一次在新克隆目录里运行以下命令，创建名为 os-course 的容器。

```powershell
$repo = (Get-Location).Path
$image = 'swr.cn-north-4.myhuaweicloud.com/openeuler-embedded/uniproton:v004'
docker pull $image
docker run -d --name os-course --mount "type=bind,source=$repo,target=/home/uniproton" --workdir /home/uniproton --entrypoint /bin/bash $image -c 'exec sleep infinity'
docker exec --user 0 os-course dnf -y install qemu-system-aarch64 gdb dtc
docker exec -it os-course /bin/bash
```

下次使用 Docker 时，在 PowerShell 执行 docker start os-course，然后 docker exec -it os-course /bin/bash。

## 编译并检查已完成实验

在容器 Bash 里执行。第一次可以直接编译仓库内的 qemu-work 源码。

```bash
lab=lab7
cd "/home/uniproton/qemu-work/$lab"
cmake -S src -B build && cmake --build build -j 2
timeout 3s qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a53 \
  -m 128M -smp 1 -nic none -display none -monitor none -serial stdio \
  -device loader,file=build/miniEuler.elf,cpu-num=0
```

把 `lab=lab7` 改成 `lab=lab1`、`lab=lab2`、`lab=lab4`、`lab=lab5` 或 `lab=lab6`，即可验证相应的实验。3 秒后返回 Bash 属于预期行为。

Lab6 启动后检查三条 `PASS`，分别对应时间片轮转、优先级顺序和 SIMD 上下文。Lab7 启动后检查四条 `PASS`，对应有界队列、计数器互斥、双任务会合与信号量等待错误处理。验收细节见 [TESTS.md](TESTS.md)。

lab4 提交的源码停在第二个对照用例，src/main.c 使用 MOV x8, #2，预期看到 syscall number: 2 和 Unimplemented syscall.。在自己的实验分支里把 #2 改为 #1、重新构建运行，即可得到 Hello, my first system call!，两轮的 EC 均为 0x15。

lab5 默认使用 OS_TICK_PER_SECOND=1000。若要复现受控 Tick 频率对照实验（源码不变，仅改频率参数），可使用独立构建目录传入 `-DOS_TICK_PER_SECOND=500` 或 `-DOS_TICK_PER_SECOND=200`，例如：

```bash
cd /home/uniproton/qemu-work/lab5
cmake -S src -B /tmp/lab5-200hz -DOS_TICK_PER_SECOND=200 && cmake --build /tmp/lab5-200hz -j 2
timeout 3s qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a53 \
  -m 128M -smp 1 -nic none -display none -monitor none -serial stdio \
  -device loader,file=/tmp/lab5-200hz/miniEuler.elf,cpu-num=0
```

下方是课程原有的鲲鹏开发板说明。

## 一、搭建开发环境

建议直接使用 `UniProton` 提供的 `docker` 镜像环境，可以避免后续使用 `CMake` 编译代码和对镜像做烧写前的签名校验时不必要的麻烦。

有关 `docker` 的安装请自行搜索相关资料。

使用如下命令拉去 `docker` 镜像:
```shell
docker pull swr.cn-north-4.myhuaweicloud.com/openeuler-embedded/uniproton:v004
```

执行完成之后，创建容器并进入（默认挂载当前执行命令的目录为容器内的/home/uniproton目录）:
```shell
docker run -it -v $(pwd):/home/uniproton swr.cn-north-4.myhuaweicloud.com/openeuler-embedded/uniproton:v004
```
至此你已经搭建好所需要的开发环境，并且与 `CMakeLists.txt` 中配置的工具链相适配。

之后每次进入 `docker` 环境无需重复创建容器的命令(否则会如字面意思一般创建很多相同的容器)，而是运行对应的容器，并使用如下命令:

```shell
> docker ps 
CONTAINER ID    IMAGE    OMMAND    CREATED    STATUS    PORTS    NAMES
Your_ID    .........

> docker exec -it Your_ID /bin/bash
```

![alt text](images/image.png)

## 二、编译、签名及烧录镜像

目前只支持在 X86 架构的 Windows 系统上操作。

### 1. 编译

以在 `lab1/` 目录下为例，只需执行如下命令：
```shell
sh ./makeMiniEuler.sh
```
所生成的镜像为 `lab1/build/miniEuler.bin` 和 `lab1/build/miniEuler.elf`，后续签名和烧写我们使用 `.bin` 文件

### 2. 签名

将 `miniEuler.bin` 文件复制到 `KunPengDevBoard-SignTool/output/Image` 文件（*NB: `miniEuler.bin` 和 `Image` 是相同的文件，只是文件名不一样*）

进入 `KunPengDevBoard-SignTool/` 目录下执行以下命令完成签名(在 `docker` 镜像中执行):
```shell
sh ./sign_image.sh
```

签名后的文件依旧是 `KunPengDevBoard-SignTool/output/Image` 文件

### 3. 烧录

#### a. 烧录环境准备

需要准备 `IPOP4.1.exe` 和 `FTP Server`。关于 `FTP Server` 推荐使用 [FileZilla Server](https://www.filezilla.cn/download/server) 搭建。
需要注意以下几点：
- 确保 `FTP Server` 开启了用户 `1` 
- 确保 `FTP` 通信没有被 Windows 防火墙拦截（简单有效但不太安全的解决方案：关闭所有防火墙）
- 关于 `Authentication` 可以直接使用默认设置 `Do not require authentication`

![alt text](images/image2.png)

至此烧录环境搭建成功。

#### b. 硬件连线

需要连接网线、MicroUSB 调试线和电源，lab10 需要单独的 USB 转 TTL 模块来与 UART2 进行通信，引脚图如图所示：

![alt text](images/image-6.png)

连接完网线之后将以太网配置成如下静态IP：

![alt text](images/image-1.png)

#### c. 烧录

打开 `IPOP4.1.exe` 连接 `COM` 端口：

![alt text](images/image-2.png)

给开发板上电，并在 `IPOP` 中不断按 `delete` 建，直至进入BIOS，如图为成功界面：

![alt text](images/image-3.png)


依次输入如下命令:

```shell
ifconfig -s eth0 192.168.2.50 255.255.255.0 192.168.2.1 # 设置开发板的IP地址
emmc 2
provision 192.168.2.11 -u 1 -p 1 -f lab10 -a 0x28FFDF00 # 通过 FTP 下载镜像文件，lab10记得修改为对应的文件名
emmc 11 0x28FFDF00 0x1000000 0x2700000 0x0
```

结果如图所示：

![alt text](images/image-4.png)

重新上电即可运行烧录的镜像。

![alt text](images/image-5.png)

## 三、各个实验结果

各个实验的镜像在 `release/` 目录下。

### lab 1

![alt text](images/image-7.png)

### lab 2

![alt text](images/image-8.png)

### lab 4

![alt text](images/image-9.png)

### lab 5

![alt text](images/image-10.png)

### lab 6

![alt text](images/image-11.png)

### lab 7

![alt text](images/image-12.png)

### lab 8

![alt text](images/image-13.png)

### lab 10

![alt text](images/image-14.png)

Shell 界面：

![alt text](images/image-15.png)
