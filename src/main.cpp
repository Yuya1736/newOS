#include "parser.h"
#include "scheduler.h"

#include <cstdio>
#include <exception>

#ifdef _WIN32
#include <windows.h>
#endif

static void printResult(const SimResult& r, int slice) {
    std::printf("=== 阶段3：中期联调（RR，时间片 %d） ===\n\n", slice);

    std::printf("进程表:\n");
    for (const PCB& p : r.procs) {
        if (p.ioAfter >= 0) {
            std::printf("  %-6s 到达 %d  CPU %d  I/O %d  CPU %d",
                        p.pid.c_str(), p.arrival, p.ioAfter, p.ioLen,
                        p.cpu - p.ioAfter);
        } else {
            std::printf("  %-6s 到达 %d  CPU %d", p.pid.c_str(), p.arrival, p.cpu);
        }
        std::printf("\n");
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
        int response = p.start - p.arrival;
        std::printf("  %-6s 响应=%d 完成=%d 周转=%d 带权=%.2f\n",
                    p.pid.c_str(), response, p.finish, turnaround,
                    static_cast<double>(turnaround) / p.cpu);
        busy += p.cpu;
    }
    std::printf("\n  makespan=%d  切换=%d  CPU 利用率=%.1f%%\n", r.makespan,
                r.switches,
                r.makespan > 0 ? 100.0 * busy / r.makespan : 0.0);
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    if (argc < 2) {
        std::printf("用法: %s <负载文件> [时间片]\n", argv[0]);
        std::printf("示例: %s samples/rr.txt 2\n", argv[0]);
        return 1;
    }

    try {
        int slice = argc >= 3 ? std::stoi(argv[2]) : 2;
        SimResult result = runRR(loadProcs(argv[1]), slice);
        printResult(result, slice);
    } catch (const std::exception& e) {
        std::printf("出错了: %s\n", e.what());
        return 1;
    }
    return 0;
}