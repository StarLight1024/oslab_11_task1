# 操作系统设计实践：集成实验 OS（任务 1）

本目录是操作系统系列实验（三）～（十）的整合结果，基于 xv6-riscv，
在同一个内核中实现了系统调用管理与测试、分页与缺页、Trap 工具、
COW、多核内存分配、读写锁、MLFQ 调度、大文件与符号链接。

## 快速开始

依赖：`riscv64-unknown-elf-gcc`、`qemu-system-riscv64`、GNU make。

```sh
make clean
make                    # 内核 + 用户程序 + fs.img
make qemu               # 3 个 CPU，128 MiB 内存
```

也可以直接运行已有的镜像：

```sh
make qemu-fs
```

超级页模式由编译选项控制（默认开启）：

```sh
make clean && make KERNEL_SUPERPAGE=0   # 内核直接映射使用 4 KiB 页
make clean && make KERNEL_SUPERPAGE=1   # 使用 2 MiB Sv39 超级页
```

运行时用 `pgtbltest` 中的 `superconf(0)` 查询当前模式（1=4 KiB，2=2 MiB）。

## 目录结构

```
.
├── Makefile              # 统一构建；KERNEL_SUPERPAGE 配置
├── README.md
├── kernel/               # 内核
│   ├── kalloc.c          # 每 CPU 空闲链表 + 页引用计数
│   ├── spinlock.c        # 自旋锁与读者优先/写者优先的读写锁
│   ├── proc.c            # 进程生命周期 + 多核 MLFQ
│   ├── trap.c            # Trap、时钟、Alarm、COW 缺页入口
│   ├── vm.c              # 页表、COW、vmprint、pgaccess、超级页
│   ├── syscall.c         # 分发表、systrace、sandbox 拦截
│   ├── sysproc.c         # 管理/调度/内存/Trap 工具系统调用
│   ├── sysfile.c         # 文件系统调用、symlink、lstat
│   ├── fs.c/fs.h         # 单级 + 二级间接索引、目录与 inode
│   └── ...
├── user/                 # 用户态工具与测试
│   ├── systest.c         # 时钟/进程/同步互斥/IPC/文件元数据
│   ├── pgtbltest.c       # PTE、页表图、共享页、pgaccess、超级页
│   ├── cowtest.c         # COW 隔离
│   ├── mlfqtest.c        # MLFQ 降级与 boost
│   ├── rwtest.c          # 时钟读写锁与每 CPU 分配器并发
│   ├── bigfiletest.c     # 大文件（二级间接索引）
│   ├── symlinktest.c     # 符号链接
│   ├── alarmtest.c       # sigalarm/sigreturn
│   ├── btool.c           # 内核栈回溯
│   ├── trace.c/sandbox.c/sysinfo.c/kdump.c
│   └── ...
└── mkfs/                 # 100 MB 文件系统镜像构造器
```

## 任务 1 功能对照

| 要求 | 实现 | 验证 |
|---|---|---|
| 统一目录树、编译配置、注释 | 本 Makefile / README；关键函数均有说明 | `make` |
| 系统调用测试工具集：时钟、进程、同步互斥、IPC、目录/文件元数据 | `user/systest.c` | `systest` |
| 系统调用跟踪 | `SYS_trace` + `user/trace.c` | `trace 32 grep hello README` |
| 内核数据结构查询 | `sysinfo`、`cpuinfo`、`procdump` / `user/kdump.c` | `sysinfo`、`kdump` |
| 可配置系统调用沙箱 | `SYS_interpose`，掩码 + open 路径前缀白名单 | `sandbox 32768 - cat README` |
| 页表映射关系图 | `SYS_vmprint` / `vmprint()` | `pgtbltest` |
| 页表项属性查询 | `SYS_pgpte` | `pgtbltest` |
| 基于共享页的内核数据查询 | `USYSCALL` 只读共享页 + `ugetpid()` | `pgtbltest` |
| 可配置超级页 | `KERNEL_SUPERPAGE` 编译配置；`SYS_superconf` 查询 | `pgtbltest` |
| Backtrace | `backtrace()` + `SYS_backtrace` | `btool` |
| 定时器工具 | `SYS_timerinfo`、`SYS_sigalarm`、`SYS_sigreturn` | `sysinfo`、`alarmtest` |
| COW | `uvmcopy`/`vmfault`/`copyout` + 页引用计数 | `cowtest`、`usertests` |
| 多核内存分配器 | 每 CPU 空闲链表 + 跨 CPU 窃取 | `rwtest`、`cpuinfo` |
| 读写锁 | `rwspinlock`，读者读、写者优先，`tickslock` 使用 | `rwtest` |
| 多核 MLFQ | 三级队列、时间片、降级、周期 boost | `mlfqtest` |
| 大文件 | `NDIRECT=11`，增加二级间接索引，`MAXFILE=65803` | `bigfiletest`、`usertests writebig` |
| 符号链接 | `SYS_symlink`、`open()` 跟随、`lstat` 不跟随 | `symlinktest` |

## 关键系统调用

新增编号从 22 开始（完整表见 `kernel/syscall.h`）：

```
symlink trace sysinfo interpose sigalarm sigreturn
pgpte vmprint pgaccess superconf backtrace timerinfo
getlevel procdump cpuinfo lstat
```

- `trace(mask)`：按位跟踪，打印 `pid: syscall name -> ret`；
  `fork()` 继承掩码。
- `interpose(mask, path)`：按位拒绝系统调用；`path != "-"` 时
  `open()` 只能使用该前缀下的路径；`fork()` 继承策略。
- `sysinfo(&si)`：空闲页、空闲字节、进程数、ticks。
- `pgpte(va)`：返回当前进程的 PTE；`vmprint()` 打印页表树。
- `pgaccess(start, n, bits)`：读取并清除 `PTE_A`，按位返回。
- `superconf(mode)`：0 查询；只接受当前编译模式。
- `timerinfo(&ti)`：ticks、uptime、CPU、MLFQ level、剩余时间片。
- `lstat(path, &st)`：不跟随最后一级符号链接的元数据。

## 验证

进入 xv6 后依次运行：

```sh
systest        # 时钟、fork/wait、管道信号量、文件/目录元数据
pgtbltest      # PTE、vmprint、ugetpid、pgaccess、superconf
cowtest        # 父子进程写隔离
rwtest         # 多进程并发 uptime/sysinfo
mlfqtest       # CPU 密集后降级，睡眠跨 boost 后回到 level 0
bigfiletest    # 12000 个数据块（二级间接索引）
symlinktest    # 符号链接链、环、悬空链接
alarmtest      # test0..test3
btool          # 内核栈回溯
kdump          # 进程表 + 定时器状态
trace 32 grep hello README
sandbox 32768 - cat README
```

`usertests -q` 也用于回归；由于 `writebig` 要写 65803 个块，
QEMU 下耗时较长，可单独运行 `usertests writebig`。

## 设计说明

### COW 与页引用计数
`kalloc.c` 为每个物理页维护 `refcnt[]`。`uvmcopy()` 不再复制数据，
而是把可写页标成只读并置 `PTE_COW`，同时增加引用；写缺页在
`vmfault()` 中分配新页、复制、改 PTE，并 `kfree()` 旧引用。
`copyout()` 也会先拆 COW，保证内核写用户页的正确性。只有最后一个
引用释放时，`kfree()` 才把页放回空闲链表。

### 每 CPU 分配器与读写锁
每个 CPU 有独立的 `kmem[cpu]` 空闲链表和锁；本地为空时整链表窃取
另一个 CPU 的空闲页，避免全局大锁。`tickslock` 改为读写锁：时钟
中断是唯一写者，`uptime`/`pause`/`timerinfo` 是读者。写者优先通过
`waiting_writers` 阻止新读者，避免写者饿死。

### 多核 MLFQ
三个优先级队列，level 0 最高，时间片为 1/2/4 ticks。进程用完时间片
降一级；每 20 ticks 全体 boost 到 level 0。调度器由每个 CPU 独立调用，
通过 `runq.lock` 安全共享队列；更高优先级进程可抢占当前进程。

### 大文件
`struct dinode` 保持 64 字节：`NDIRECT` 从 12 改为 11，腾出一个
地址放二级间接根。`bmap()` 增加外层/内层两级索引，`itrunc()` 递归
释放。`MAXFILE = 11 + 256 + 65536 = 65803` 块。

### 超级页
`kvmmake()` 在 `KERNEL_SUPERPAGE=1` 时用 level-1 的 2 MiB 叶子映射
内核直接映射区；`KERNEL_SUPERPAGE=0` 退回 4 KiB 映射。用户页表仍
使用 4 KiB 页，`vmprint()` 能识别 level-1 叶子。

## 组员导入与协作

推荐把整个 `oslab_11_task1/` 目录作为仓库根目录共享：

```sh
# 解压后进入目录
cd oslab_11_task1
make clean
make
make qemu
```

环境需要：

- `riscv64-unknown-elf-gcc`（或 `riscv64-linux-gnu-gcc`，Makefile 会自动探测）
- `qemu-system-riscv64`（QEMU >= 7.2）
- GNU make、perl

Ubuntu / WSL 可参考：

```sh
sudo apt update
sudo apt install build-essential perl \
  gcc-riscv64-unknown-elf qemu-system-misc
```

`fs.img` 是由 `mkfs` 生成的 100 MB 镜像，**不要提交**；`.gitignore`
已排除 `fs.img`、`*.o`、`kernel/kernel`、`user/_*` 等构建产物。
组员第一次运行 `make` 会自动生成。

多人协作建议使用 Git：

```sh
git init
git add .
git commit -m "integrated xv6 final task 1"
git remote add origin <组仓库地址>
git push -u origin main
```

每个人修改内核/用户程序后，先 `make` 自测，再提交源码；
`fs.img`、`target/`、`*.o`、`*.d`、`kernel/kernel` 和 `user/_*`。

如果只是临时分享，可以直接发送打包好的源码归档，解压后执行上面的
`make clean && make && make qemu` 即可。

## 上传范围

本目录是任务 1 的独立交付目录，只包含组员构建和验收所需的内容：

- `kernel/`、`user/`、`mkfs/`、`Makefile`：完整 OS 源码与构建配置
- `README.md`、`docs/`：构建、使用与验证说明
- `scripts/run-qemu.sh`：QEMU 启动脚本
- `LICENSE`、`.gitignore`

已排除：`oslab_final.pdf`、`extras/rust-lab10/`、`.git/`、
`fs.img`、`kernel/kernel`、`*.o`、`*.d`、`*.asm`、`*.sym`、`user/_*`。
上传或分享本目录即可。
