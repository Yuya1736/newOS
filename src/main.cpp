#include "parser.h"
#include "scheduler.h"

#include <cstdio>
#include <exception>

#ifdef _WIN32
#include <windows.h>
#endif

static void printResult(const SimResult& r) {
    std::printf("=== 阶段1：环境与接口（无 I/O，FCFS） ===\n\n");

    std::printf("进程表:\n");
    for (const PCB& p : r.procs) {
        std::printf("  %-6s 到达 %d  CPU %d\n", p.pid.c_str(), p.arrival, p.cpu);
    }

    std::printf("\n时间线:\n");
    for (const Segment& s : r.timeline) {
        std::printf("  [%d,%d) %s\n", s.begin, s.end,
                    s.pid.empty() ? "空闲" : s.pid.c_str());
    }

    std::printf("\n日志:\n");
    for (const Event& e : r.events) {
        std::printf("  t=%-2d %-6s %s", e.time, e.pid.c_str(), e.type.c_str());
        if (!e.note.empty()) std::printf("（%s）", e.note.c_str());
        std::printf("\n");
    }

    std::printf("\n统计:\n");
    int busy = 0;
    for (const PCB& p : r.procs) {
        int turnaround = p.finish - p.arrival;
        std::printf("  %-6s 完成=%d 周转=%d 带权=%.2f\n",
                    p.pid.c_str(), p.finish, turnaround,
                    static_cast<double>(turnaround) / p.cpu);
        busy += p.cpu;
    }
    std::printf("\n  makespan=%d  CPU 利用率=%.1f%%\n", r.makespan,
                r.makespan > 0 ? 100.0 * busy / r.makespan : 0.0);
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    if (argc < 2) {
        std::printf("用法: %s <负载文件>\n", argv[0]);
        return 1;
    }

    try {
        SimResult result = runFCFS(loadProcs(argv[1]));
        printResult(result);
    } catch (const std::exception& e) {
        std::printf("出错了: %s\n", e.what());
        return 1;
    }
    return 0;
}