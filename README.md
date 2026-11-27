# CPU 调度模拟器（简化版）

操作系统课程设计题目 1：**CPU 调度器模拟系统 —— 时间片与优先级**。

按任务书推荐步骤实现前三个阶段。重点是把进程状态变化和调度过程看明白，所以代码拆成几个小文件，流程尽量直白；输入按正常情况处理，不做复杂校验。

| 阶段 | 内容 | 状态 |
| --- | --- | --- |
| 1）环境与接口 | 定义文本输入、PCB 和日志字段，跑通输入 → 执行 → 输出 | 已完成 |
| 2）状态机与基本算法 | RR 时间片轮转，加入到达、抢占、退出、阻塞与唤醒 | 已完成 |
| 3）中期联调 | 合并输入、时钟、RR 和日志，用 RR 与 I/O 用例核对 | 已完成 |

---

## 构建与运行

```bash
./build.sh
./newos.exe samples/rr.txt 2
```

Windows 也可以直接运行 `build.bat`。第二个参数是时间片，不写默认 2。

## 输入格式

每行一个进程，`#` 开头是注释：

```
pid,到达时刻,CPU1[,I/O 时长,CPU2]
```

字段按执行顺序排列：先跑 CPU1，再做 I/O，最后跑 CPU2。后两个字段不写就表示后面没有 I/O。

```txt
P1,0,4         CPU 4
P2,1,2,3,3     2 CPU -> I/O 3 -> 3 CPU
```

## PCB 字段

| 字段 | 含义 |
| --- | --- |
| `pid` | 进程标识 |
| `arrival` | 到达时刻 |
| `cpu` | CPU 总需求 |
| `remaining` | 剩余 CPU |
| `state` | READY / RUNNING / BLOCKED / DONE |
| `start` | 首次运行时刻 |
| `finish` | 完成时刻 |
| `ioAfter` / `ioLen` | 第一段 CPU（CPU1）、I/O 时长 |

## 日志字段

| 字段 | 含义 |
| --- | --- |
| `time` | 事件时刻 |
| `pid` | 进程 |
| `type` | 到达 / 运行 / 阻塞 / 唤醒 / 时间片到期 / 结束 |
| `note` | 补充说明 |

---

## 阶段1：环境与接口

只做一条最简单的链路：读文本 → 建立 PCB → 按 FCFS 运行 → 打印时间线和日志。

```bash
./newos.exe samples/basic.txt
```

## 阶段2：状态机与基本算法

调度改成 **RR 时间片轮转**：

- 就绪队列先进先出，每个进程一次最多跑一个时间片，用完回队尾；
- 进程用掉第一段 CPU（CPU1）后进入 BLOCKED，经过 I/O 时长后自动唤醒回就绪队列，再继续执行 CPU2；
- CPU 空闲时记为“空闲”时间段；
- 同一时刻的处理顺序：**完成 → 唤醒 → 到达 → 时间片到期 → 调度**。

```bash
./newos.exe samples/rr.txt 2      # 运行中到达 + 时间片到期
./newos.exe samples/io.txt 2      # 阻塞期间另一个进程运行
```

统计里给出每个进程的响应时间、周转时间、带权周转时间，以及总的切换次数和 CPU 利用率。

## 阶段3：中期联调

输入、时钟、RR 和日志已经合在一起，这一阶段用五组用例跑一遍并核对时间线：

| 用例 | 时间片 | 预期时间线 | 核对点 |
| --- | --- | --- | --- |
| `samples/interleave.txt` | 2 | `[0,2) P1 [2,4) P2 [4,5) P1 [5,7) P2` | P1 阻塞时 P2 补上，唤醒后 P1 排在 P2 前面（先唤醒先入队） |
| `samples/io_wakeup.txt` | 2 | `[0,1) P1 [1,3) 空闲 [3,4) P1` | 唯一的进程阻塞时 CPU 空闲，t=3 唤醒继续 |
| `samples/multi.txt` | 2 | `[0,2) P1 [2,4) P3 [4,6) P1 [6,8) 空闲 [8,11) P2` | 运行中到达、先执行完短作业、空闲区间 |
| `samples/order_same_time.txt` | 1 | `[0,1) P1 [1,2) P2 [2,3) P1 [3,4) P2 [4,6) P1` | t=3 唤醒与到期同刻：日志里先“唤醒 P2”再“P1 时间片到期” |
| `samples/multi_io.txt` | 2 | `[0,2) P1 [2,3) P2 [3,4) P3 [4,6) P1 [6,7) P3 [7,9) P2` | 多进程先后阻塞，唤醒后按入队顺序竞争 |

```bash
./newos.exe samples/interleave.txt 2
./newos.exe samples/io_wakeup.txt 2
./newos.exe samples/multi.txt 2
./newos.exe samples/order_same_time.txt 1
./newos.exe samples/multi_io.txt 2
```

## 目录结构

```
newOS/
├─ src/
│  ├─ model.h        PCB、事件、时间线、结果结构
│  ├─ parser.h/.cpp  读取负载文件
│  ├─ scheduler.h/.cpp  RR 调度执行
│  └─ main.cpp       程序入口与输出
├─ samples/          示例负载
├─ 阶段1-运行命令.txt / 阶段2-运行命令.txt / 阶段3-运行命令.txt
├─ build.sh / build.bat
└─ README.md
```