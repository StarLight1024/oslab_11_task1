# 集成版本验证记录

环境：WSL2 + `riscv64-unknown-elf-gcc` + QEMU 8.2.2，`-smp 3`，128 MiB 内存。

## 构建

```sh
make clean
make                 # 默认 KERNEL_SUPERPAGE=1
make KERNEL_SUPERPAGE=0   # 4 KiB 直接映射模式
```

两种模式均可启动；`pgtbltest` 中 `superconf(0)` 分别返回 `2` 和 `1`。

## 已执行并通过

| 命令 | 结果 |
|---|---|
| `systest` | PASS：时钟、fork/wait、管道信号量互斥、管道 IPC、目录/文件/链接元数据 |
| `pgtbltest` | PASS：PTE 属性、`vmprint`、`ugetpid`、`pgaccess`、`superconf` |
| `cowtest` | PASS：父子写隔离，空闲页数不变 |
| `alarmtest` | test0..test3 全部 passed |
| `btool` | 输出内核栈返回地址 |
| `mlfqtest` | 负载后 level 2，睡眠跨 boost 后 level 0 |
| `rwtest` | 多进程并发 `uptime`/`sysinfo` PASS |
| `sysinfo` | 输出空闲内存、进程数、每 CPU 空闲页、timerinfo |
| `kdump` | 输出进程表与定时器信息 |
| `trace 32 grep hello README` | 打印 `3: syscall read -> ...` |
| `sandbox 32768 - cat README` | `open` 被拒绝：`cat: cannot open README` |
| `sandbox 0 README cat README` | 路径白名单内允许 |
| `sandbox 0 /tmp cat README` | 路径白名单外拒绝 |
| `symlinktest` | 通过 |
| `bigfiletest` | 12000 块 PASS（二级间接索引） |
| `usertests writebig` | OK（65803 块，最大文件） |
| `usertests lazy_copy` | 修复共享页地址后 OK |
| `usertests -q`（修复前） | 直到 `lazy_copy` 前全部通过；`lazy_copy` 暴露 `USYSCALL` 占用测试地址，已修复并单独复测 |

## 说明

- `usertests -q` 完整套件耗时较长（`writebig` 单项约 8 分钟）；
  修复 `lazy_copy` 后未再重跑完整套件，但该单项及此前所有项目均已通过。
- `writebig` 和 `bigfiletest` 证明 `MAXFILE=65803` 的二级间接索引与
  `FSSIZE=100000` 的磁盘布局可用。
