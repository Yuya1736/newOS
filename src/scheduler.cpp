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

        // 推进一个时间单位：处于就绪状态的进程累计就绪等待
        for (int i = 0; i < n; ++i) {
            if (procs[i].state == READY) ++procs[i].readyWait;
        }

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
// 两级反馈队列：高队列优先，低队列只在没有高队列进程时运行
SimResult runFeedback(std::vector<PCB> procs, FBParams prm) {
    if (prm.q1Slice < 1) prm.q1Slice = 1;
    if (prm.q2Slice < 1) prm.q2Slice = 1;
    if (prm.quota < 1) prm.quota = 1;
    if (prm.boost < 1) prm.boost = 1;

    std::stable_sort(procs.begin(), procs.end(),
                     [](const PCB& a, const PCB& b) { return a.arrival < b.arrival; });

    SimResult r;
    const int n = static_cast<int>(procs.size());
    std::deque<int> q1;             // 高队列，存进程下标
    std::deque<int> q2;             // 低队列
    int clock = 0;
    int done = 0;
    int nextArrival = 0;
    int running = -1;
    int sliceLeft = 0;
    int curLevel = LEVEL_HIGH;       // 正在运行的进程所在队列
    int demotePending = -1;         // 上一时间单位刚用完配额、待登记降级的进程
    std::string lastPid;
    std::string curPid;
    int segBegin = 0;

    auto levelName = [](int level) { return level == LEVEL_HIGH ? "高队列" : "低队列"; };
    auto pushReady = [&](int idx) {
        PCB& p = procs[idx];
        p.state = READY;
        if (p.level == LEVEL_HIGH) {
            q1.push_back(idx);
        } else {
            p.q2Wait = 0;
            q2.push_back(idx);
        }
    };

    for (;;) {
        // 1. 唤醒：回到阻塞前所在队列的队尾
        for (int i = 0; i < n; ++i) {
            if (procs[i].state == BLOCKED && procs[i].ioFinish == clock) {
                PCB& p = procs[i];
                std::string note = std::string("I/O 完成，回到") + levelName(p.level) + "队尾";
                pushReady(i);
                r.events.push_back({clock, p.pid, "唤醒", note});
            }
        }

        // 2. 到达：新进程从高队列进入
        while (nextArrival < n && procs[nextArrival].arrival <= clock) {
            PCB& p = procs[nextArrival];
            p.level = LEVEL_HIGH;
            p.highUsed = 0;
            p.q2Wait = 0;
            pushReady(nextArrival);
            r.events.push_back({clock, p.pid, "到达",
                                "CPU 需求 " + std::to_string(p.cpu) + "，进入高队列"});
            ++nextArrival;
        }

        // 3. 降级：高队列累计配额用尽，进入低队列尾
        if (demotePending >= 0) {
            PCB& p = procs[demotePending];
            std::string note = "高队列累计 CPU " + std::to_string(p.highUsed) +
                               " 达到配额 " + std::to_string(prm.quota);
            if (sliceLeft > 0) note += "，丢弃剩余时间片 " + std::to_string(sliceLeft);
            p.level = LEVEL_LOW;
            p.q2Wait = 0;
            p.state = READY;
            q2.push_back(demotePending);
            r.events.push_back({clock, p.pid, "降级", note});
            ++r.demotions;
            demotePending = -1;
            sliceLeft = 0;
        }

        // 4. 时间片到期：回到本队列队尾
        if (running >= 0 && sliceLeft == 0) {
            PCB& p = procs[running];
            std::string note = levelName(curLevel);
            pushReady(running);
            r.events.push_back({clock, p.pid, "时间片到期", note});
            running = -1;
        }

        // 5. 提升：低队列连续等待达到阈值，升入高队列尾
        for (auto it = q2.begin(); it != q2.end();) {
            PCB& p = procs[*it];
            if (p.q2Wait >= prm.boost) {
                p.level = LEVEL_HIGH;
                p.highUsed = 0;
                p.q2Wait = 0;
                q1.push_back(*it);
                r.events.push_back({clock, p.pid, "提升",
                                    "低队列等待 " + std::to_string(prm.boost) +
                                    " 达到阈值，高队列配额重置"});
                ++r.promotions;
                it = q2.erase(it);
            } else {
                ++it;
            }
        }

        // 6. 抢占：高队列有就绪进程时剥夺低队列正在运行者
        if (running >= 0 && curLevel == LEVEL_LOW && sliceLeft > 0 && !q1.empty()) {
            PCB& p = procs[running];
            p.state = READY;
            p.q2Wait = 0;
            q2.push_front(running);
            r.events.push_back({clock, p.pid, "抢占", "高队列有就绪进程，让出 CPU"});
            ++r.preemptions;
            running = -1;
        }

        // 7. 调度：高队列优先
        if (running < 0 && (!q1.empty() || !q2.empty())) {
            if (!q1.empty()) {
                running = q1.front();
                q1.pop_front();
                curLevel = LEVEL_HIGH;
                sliceLeft = prm.q1Slice;
            } else {
                running = q2.front();
                q2.pop_front();
                curLevel = LEVEL_LOW;
                sliceLeft = prm.q2Slice;
                procs[running].q2Wait = 0;
            }
            PCB& p = procs[running];
            p.state = RUNNING;
            if (p.start < 0) p.start = clock;
            if (!lastPid.empty() && lastPid != p.pid) ++r.switches;
            lastPid = p.pid;
            r.events.push_back({clock, p.pid, "运行",
                                std::string(levelName(curLevel)) + "，时间片 " +
                                std::to_string(sliceLeft)});
        }

        std::string who = running >= 0 ? procs[running].pid : std::string();
        if (who != curPid) {
            if (clock > segBegin) r.timeline.push_back({segBegin, clock, curPid});
            segBegin = clock;
            curPid = who;
        }

        if (done == n) break;

        // 推进一个时间单位：就绪进程累计等待，低队列另计提升阈值
        for (int i = 0; i < n; ++i) {
            if (procs[i].state == READY) {
                ++procs[i].readyWait;
                if (procs[i].level == LEVEL_LOW) ++procs[i].q2Wait;
            }
        }

        if (running < 0) {
            ++clock;
        } else {
            PCB& p = procs[running];
            --p.remaining;
            ++p.cpuUsed;
            if (curLevel == LEVEL_HIGH) ++p.highUsed;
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
                if (curLevel == LEVEL_HIGH && p.highUsed >= prm.quota) {
                    // 配额恰在进入 I/O 这一刻用尽：阻塞结束后直接回低队列
                    p.level = LEVEL_LOW;
                    p.q2Wait = 0;
                    r.events.push_back({clock, p.pid, "降级",
                                        "高队列累计 CPU " + std::to_string(p.highUsed) +
                                        " 达到配额 " + std::to_string(prm.quota) +
                                        "，阻塞结束后进入低队列"});
                    ++r.demotions;
                }
                running = -1;
            } else if (curLevel == LEVEL_HIGH && p.highUsed >= prm.quota) {
                // 配额恰好在这一个时间单位用尽：下一拍登记降级
                p.state = READY;
                demotePending = running;
                running = -1;
            }
        }
    }

    if (clock > segBegin) r.timeline.push_back({segBegin, clock, curPid});
    r.procs = procs;
    r.makespan = clock;
    return r;
}
