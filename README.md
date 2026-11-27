# OS Labs 使用指南

## 小组快速开始

在线浏览用 GitHub 网页，克隆和同步代码用 Git。要自己构建和运行实验，请再安装 Docker Desktop 并启动 Linux 引擎。以下步骤适用于 Windows x64。AArch64 交叉编译器、CMake 和 Python 已包含在课程镜像内，QEMU、GDB 和设备树工具也在同一个容器中安装。[Docker Desktop 安装说明](https://docs.docker.com/desktop/setup/install/windows-install/)

### 1. 克隆仓库并创建容器

第一次配置时，在 **Windows PowerShell** 逐行执行。以下克隆方式会按需下载文件，先取八个 lab 和组内仿真源码。课程自带的 76 MiB `mk_tf_img/fw/initrd` 属于开发板镜像目录。需要在实物板上实验时，可以在仓库中执行 `git sparse-checkout disable` 下载完整文件。[Git 稀疏检出说明](https://git-scm.com/docs/git-sparse-checkout)

```powershell
git clone --filter=blob:none --sparse --branch main https://github.com/LingXunFurry/os-course.git
Set-Location -LiteralPath '.\os-course'
git sparse-checkout set lab1 lab2 lab4 lab5 lab6 lab7 lab8 lab10 qemu-work
```

已经克隆的同学直接打开自己的仓库目录。运行 `docker version`，看到 `Server` 信息后再拉取镜像。

```powershell
docker version
$repo = (Get-Location).Path
$image = 'swr.cn-north-4.myhuaweicloud.com/openeuler-embedded/uniproton:v004'
docker pull $image
docker run -d --name os-course --mount "type=bind,source=$repo,target=/home/uniproton" --workdir /home/uniproton --entrypoint /bin/bash $image -c 'exec sleep infinity'
docker exec --user 0 os-course dnf -y install qemu-system-aarch64 gdb dtc
docker exec -it os-course /bin/bash
```

最后一条会进入容器的 **Bash**。下次使用时，在 PowerShell 执行 `docker start os-course` 和 `docker exec -it os-course /bin/bash` 即可。输入 `exit` 回到 PowerShell。

### 2. 在容器内跑通 lab1

在 **容器 Bash** 逐行执行。脚本会把 `lab1/src/` 复制为可编辑的 QEMU 版本。已有副本时，直接进入 `/home/uniproton/qemu-work/lab1`，从构建命令继续。

```bash
python3 /home/uniproton/prepare-qemu-lab.py lab1
cd /home/uniproton/qemu-work/lab1
cmake -S src -B build && cmake --build build -j 2
ls -lh build/miniEuler.elf build/miniEuler.bin
```

看到两个编译产物后，继续在 Bash 中运行以下命令。串口出现 `AArch64 Bare Metal` 就说明环境跑通，QEMU 会在 3 秒后结束。

```bash
timeout 3s qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a53 \
  -m 128M -smp 1 -nic none -display none -monitor none -serial stdio \
  -device loader,file=build/miniEuler.elf,cpu-num=0
```

仿真源码位于 Windows 仓库内的 `qemu-work/lab1/src/`，可以用 VS Code 编辑。准备后续实验时，把脚本参数换成 `lab2`、`lab4`、`lab5`、`lab6`、`lab7`、`lab8` 或 `lab10`，再进入相应副本构建。

### 3. 同步小组版本

在 **PowerShell** 的仓库目录执行 `git switch main` 和 `git pull --ff-only`，再从最新的 `main` 开实验分支，例如 `git switch -c lab1-uart`。提交时用 `git add -- qemu-work/lab1/src/` 暂存实验源码。构建产物和本地运行日志由 `.gitignore` 排除。队友用各自的分支提交，完成后通过 Pull Request 合并。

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
