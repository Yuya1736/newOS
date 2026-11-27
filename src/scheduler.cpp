#include "scheduler.h"

#include <algorithm>
#include <deque>

// 同一时刻的处理顺序：完成 -> 唤醒 -> 到达 -> 时间片到期 -> 调度
SimResult runRR(std::vector<PCB> procs, int slice) {
    if (slice < 1) slice = 1;

    // 先按到达时刻排好，后面就按顺序登记到达
    std::stable_sort(procs.begin(), procs.end(),
                     [](const PCB& a, const PCB& b) { return a.arrival < b.arrival; });

    SimResult r;
    const int n = static_cast<int>(procs.size());
    std::deque<int> ready;          // 就绪队列，存进程下标
    int clock = 0;
    int done = 0;
    int nextArrival = 0;            // 下一个到达的进程的下标
    int running = -1;               // 正在运行的下标，-1 表示 CPU 空闲
    int sliceLeft = 0;              // 当前进程还剩多少时间片
    std::string lastPid;            // 上一次被调度的进程，用于统计切换
    std::string curPid;             // 时间线当前段的占用者，空表示空闲
    int segBegin = 0;

    for (;;) {
        // 1. 唤醒：I/O 到点的进程回到就绪队列
        for (int i = 0; i < n; ++i) {
            if (procs[i].state == BLOCKED && procs[i].ioFinish == clock) {
                procs[i].state = READY;
                ready.push_back(i);
                r.events.push_back({clock, procs[i].pid, "唤醒", "I/O 完成"});
            }
        }

        // 2. 到达
        while (nextArrival < n && procs[nextArrival].arrival <= clock) {
            PCB& p = procs[nextArrival];
            p.state = READY;
            ready.push_back(nextArrival);
            r.events.push_back({clock, p.pid, "到达",
                                "CPU 需求 " + std::to_string(p.cpu)});
            ++nextArrival;
        }

        // 3. 时间片到期：把当前进程放回队尾
        if (running >= 0 && sliceLeft == 0) {
            procs[running].state = READY;
            ready.push_back(running);
            r.events.push_back({clock, procs[running].pid, "时间片到期", ""});
            running = -1;
        }

        // 4. 调度：CPU 空闲时取队首
        if (running < 0 && !ready.empty()) {
            running = ready.front();
            ready.pop_front();
            PCB& p = procs[running];
            p.state = RUNNING;
            if (p.start < 0) p.start = clock;
            sliceLeft = slice;
            if (!lastPid.empty() && lastPid != p.pid) ++r.switches;
            lastPid = p.pid;
            r.events.push_back({clock, p.pid, "运行",
                                "RR 时间片 " + std::to_string(slice)});
        }

        // 记录时间线：占用 CPU 的进程变了就切一段
        std::string who = running >= 0 ? procs[running].pid : std::string();
        if (who != curPid) {
            if (clock > segBegin) r.timeline.push_back({segBegin, clock, curPid});
            segBegin = clock;
            curPid = who;
        }

        // 全部完成就收尾
        if (done == n) break;

        if (running < 0) {
            // CPU 空闲一个时间单位（时间线由打印时合并）
            ++clock;
        } else {
            PCB& p = procs[running];
            --p.remaining;
            ++p.cpuUsed;
            --sliceLeft;
            ++clock;

            if (p.remaining == 0) {
                p.state = DONE;
                p.finish = clock;
                r.events.push_back({clock, p.pid, "结束", ""});
                running = -1;
                ++done;
            } else if (!p.ioDone && p.ioAfter >= 0 && p.ioLen > 0 &&
                   p.cpuUsed == p.ioAfter) {
                p.state = BLOCKED;
                p.ioDone = 1;
                p.ioFinish = clock + p.ioLen;
                r.events.push_back({clock, p.pid, "阻塞",
                                    "I/O 时长 " + std::to_string(p.ioLen)});
                running = -1;
            }
        }
    }

    if (clock > segBegin) r.timeline.push_back({segBegin, clock, curPid});
    r.procs = procs;
    r.makespan = clock;
    return r;
}