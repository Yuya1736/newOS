#include "scheduler.h"

#include <algorithm>

SimResult runFCFS(std::vector<PCB> procs) {
    // 先来的进程先运行
    std::stable_sort(procs.begin(), procs.end(),
                     [](const PCB& a, const PCB& b) { return a.arrival < b.arrival; });

    SimResult r;
    int clock = 0;

    for (PCB& p : procs) {
        r.events.push_back({p.arrival, p.pid, "到达",
                            "CPU 需求 " + std::to_string(p.cpu)});

        if (clock < p.arrival) {
            r.timeline.push_back({clock, p.arrival, ""});  // CPU 空闲等待
            clock = p.arrival;
        }

        p.state = RUNNING;
        p.start = clock;
        r.events.push_back({clock, p.pid, "运行", "FCFS 调度"});

        clock += p.cpu;
        p.remaining = 0;
        p.finish = clock;
        p.state = DONE;
        r.timeline.push_back({p.start, clock, p.pid});
        r.events.push_back({clock, p.pid, "结束", ""});
    }

    // 日志按时间排列
    std::stable_sort(r.events.begin(), r.events.end(),
                     [](const Event& a, const Event& b) { return a.time < b.time; });

    r.procs = procs;
    r.makespan = clock;
    return r;
}