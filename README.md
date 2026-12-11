# CPU 调度模拟器（简化版）

操作系统课程设计题目 1：**CPU 调度器模拟系统 —— 时间片与优先级**。

按任务书推荐步骤实现全部五个阶段。重点是把进程状态变化和调度过程看明白，所以代码拆成几个小文件，流程尽量直白；输入按正常情况处理，不做复杂校验。

| 阶段 | 内容 | 状态 |
| --- | --- | --- |
| 1）环境与接口 | 定义文本输入、PCB 和日志字段，跑通输入 → 执行 → 输出 | 已完成 |
| 2）状态机与基本算法 | RR 时间片轮转，加入到达、抢占、退出、阻塞与唤醒 | 已完成 |
| 3）中期联调 | 合并输入、时钟、RR 和日志，用 RR 与 I/O 用例核对 | 已完成 |
| 4）扩展与对照 | 两级反馈队列（配额降级、等待提升、高抢占低），与 RR 对照 | 已完成 |
| 5）整理与验收 | 统计导出、一键验收脚本、验收报告与答辩提纲 | 已完成 |

---

## 构建与运行

```bash
./build.sh
./newos.exe samples/rr.txt 2
./newos.exe samples/fb_short_job.txt --compare --q1 2 --q2 4 --quota 2
./verify.sh          # 构建 + 全量时间线核对 + 统计导出
```

Windows 也可以直接运行 `build.bat`。省略模式参数时按 RR 运行，第二个参数是时间片，不写默认 2。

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
| `level` | 队列级别：1 高队列 / 2 低队列 |
| `highUsed` | 在高队列累计用掉的 CPU（配额判断） |
| `readyWait` | 累计处于就绪状态的时间 |
| `ioAfter` / `ioLen` | 第一段 CPU（CPU1）、I/O 时长 |

## 日志字段

| 字段 | 含义 |
| --- | --- |
| `time` | 事件时刻 |
| `pid` | 进程 |
| `type` | 到达 / 运行 / 阻塞 / 唤醒 / 时间片到期 / 结束 / 抢占 / 降级 / 提升 |
| `note` | 补充说明（含队列、配额、原因） |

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

统计里给出每个进程的首次响应、就绪等待、完成时刻、周转时间和带权周转时间，以及总的切换次数、CPU 利用率和空闲区间。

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

## 阶段4：扩展与对照

实现**两级反馈队列**，并与 RR 用同一负载对照。

### 反馈队列规则

- 新进程进入高队列 Q1；Q1 按时间片 `q1` 轮转，Q2 按时间片 `q2` 轮转。
- 高队列累计使用 CPU 达到 `quota` 时**降级**到 Q2 队尾；若发生在时间片中间，丢弃剩余时间片。
- 低队列连续等待达到 `boost` 时**提升**回 Q1 队尾，高队列配额重置。
- 高队列有就绪进程时立即**抢占**正在运行的低队列进程，被抢占者放回 Q2 队首。
- I/O 唤醒回到阻塞前所在队列的队尾；低队列重新累计等待时间。
- 同一时刻处理顺序：**完成 → 唤醒 → 到达 → 降级 → 时间片到期 → 提升 → 抢占 → 调度**。

命令行参数：

```text
--fb                         只运行两级反馈队列
--compare                    同一负载先后运行 RR 和反馈队列，输出对照表
--slice n                     RR 时间片（也作为反馈队列 q1 的默认值）
--q1 n --q2 n --quota n --boost n
```

默认值：`q1 = 时间片`，`q2 = 2*q1`，`quota = 2*q1`，`boost = q1+1`。

### 用例与时间线核对

| 用例 | 参数 | 预期时间线 | 核对点 |
| --- | --- | --- | --- |
| `samples/fb_same_arrival.txt` | `--q1 2 --q2 3 --quota 4 --boost 10` | `[0,2) P1 [2,4) P2 [4,6) P3 [6,8) P1 [8,10) P2 [10,13) P1` | 同时到达按轮转；P1 在 t=8 配额用尽降级 |
| `samples/fb_short_job.txt` | `--q1 2 --q2 4 --quota 2 --boost 10` | `[0,3) P1 [3,5) P2 [5,10) P1` | t=3 短作业进入高队列，立即抢占低队列 P1 |
| `samples/fb_idle.txt` | `--q1 2 --q2 3 --quota 2 --boost 2` | `[0,1) P1 [1,3) 空闲 [3,4) P1` | I/O 阻塞期间 CPU 空闲，唤醒回到原队列 |
| `samples/fb_mixed.txt` | `--q1 2 --q2 2 --quota 2 --boost 2` | `[0,2) P1 [2,4) P2 [4,6) P1 [6,8) P3 [8,14) P1` | t=2/6/10 降级，t=4/8 提升，配额随提升重置 |
| `samples/fb_io_quota.txt` | `--q1 2 --q2 2 --quota 2 --boost 3` | `[0,2) P1 [2,4) 空闲 [4,5) P1` | 配额恰在进入 I/O 时用尽：先阻塞再降级，醒来回低队列 |

```bash
./newos.exe samples/fb_same_arrival.txt --fb --q1 2 --q2 3 --quota 4 --boost 10
./newos.exe samples/fb_short_job.txt --fb --q1 2 --q2 4 --quota 2 --boost 10
./newos.exe samples/fb_idle.txt --fb --q1 2 --q2 3 --quota 2 --boost 2
./newos.exe samples/fb_mixed.txt --fb --q1 2 --q2 2 --quota 2 --boost 2
./newos.exe samples/fb_io_quota.txt --fb --q1 2 --q2 2 --quota 2 --boost 3
```

### 综合复杂样例

| 用例 | 参数 | 预期 | 核对点 |
| --- | --- | --- | --- |
| `samples/complex_mixed.txt` | `--compare --q1 2 --q2 4 --quota 2 --boost 3` | makespan=36；RR 切换=17，FB 抢占=1 降级=10 提升=9 | 长进程反复降级/提升，短作业抢占低队列 |
| `samples/complex_idle_io.txt` | `--compare --q1 2 --q2 4 --quota 2 --boost 3` | makespan=34，CPU 利用率 73.5%，空闲 `[18,26) [32,33)`；FB 抢占=1 降级=5 提升=4 | 同刻到达、两段 I/O、后段空闲区间 |
| `samples/four.txt` | `--compare --q1 2 --q2 4 --quota 2 --boost 3` | makespan=15，无空闲；RR 切换=8，FB 抢占=0 降级=4 提升=4 | 四进程入门：长进程 + 两次两段 I/O + 短作业，RR/FB 无空闲 |

```bash
./newos.exe samples/complex_mixed.txt --compare --q1 2 --q2 4 --quota 2 --boost 3
./newos.exe samples/complex_idle_io.txt --compare --q1 2 --q2 4 --quota 2 --boost 3
./newos.exe samples/four.txt --compare --q1 2 --q2 4 --quota 2 --boost 3
```

### 与 RR 对照

短作业用例同一负载下，RR 要等当前时间片结束，反馈队列可立即抢占：

```bash
./newos.exe samples/fb_short_job.txt --compare --q1 2 --q2 4 --quota 2 --boost 10
```

| 策略 | P2 首次响应 | 时间线 |
| --- | --- | --- |
| RR（时间片 2） | 1 | `[0,4) P1 [4,6) P2 [6,10) P1` |
| 反馈队列 | 0 | `[0,3) P1 [3,5) P2 [5,10) P1` |

输出中的完整指标包括：首次响应、就绪等待、完成时刻、周转时间、带权周转时间、makespan、切换次数、CPU 利用率、空闲区间；反馈队列另给出抢占/降级/提升次数。

## 阶段5：整理与验收

### 一键验收

```bash
./verify.sh
```

脚本会构建程序，逐条核对阶段 3 的 7 条和阶段 4 的 5 条时间线，并检查统计导出，共 13 项。

### 导出统计

`--export` 把逐进程指标、汇总指标和空闲区间写成 CSV：

```bash
./newos.exe samples/fb_short_job.txt --compare --q1 2 --q2 4 --quota 2 --boost 10 \
    --export out/fb_short_job_stats.csv
```

CSV 分三段：逐进程（首次响应、就绪等待、完成、周转、带权、最终队列）、汇总（makespan、切换、CPU 利用率、抢占/降级/提升）、空闲区间。

### 验收材料

- `阶段5-验收报告.md`：模型假设、接口、调度机制、同刻排序、测试数据、答辩问答。
- `阶段5-PPT提纲.md`：6–8 页答辩 PPT 提纲。
- `阶段5-运行命令.txt`：Windows 命令行下的全量复现命令。

### 图形界面（可选）

`gui.py` 是零依赖的 tkinter 可视化界面：直接调用 `newos.exe` 并解析其输出，展示时间线甘特图、逐进程统计、事件日志，以及 RR / 反馈队列对照。

```bash
python gui.py
```

- 选择负载文件会自动带入该用例的参数（例如 `fb_short_job` 自动切换到对照模式）；
- `F5` 或“运行”按钮重新运行；勾选“导出 CSV”会在运行后同时导出统计；
- 鼠标悬停在甘特图上可查看每个时间片的起止时刻。

## 目录结构

```
newOS/
├─ src/
│  ├─ model.h        PCB、事件、时间线、结果结构
│  ├─ parser.h/.cpp  读取负载文件
│  ├─ scheduler.h/.cpp  RR 与两级反馈队列调度
│  └─ main.cpp       程序入口、命令行与输出
├─ samples/          示例负载（阶段3 核对 + 阶段4 反馈队列）
├─ gui.py            tkinter 可视化界面（甘特图 + 统计 + 对照）
├─ 阶段1~5-运行命令.txt
├─ 阶段5-验收报告.md / 阶段5-PPT提纲.md
├─ verify.sh         一键验收脚本（Git Bash / WSL）
├─ build.sh / build.bat
└─ README.md
```