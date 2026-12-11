#include "parser.h"
#include "scheduler.h"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#endif

// 未指定负载文件时使用的内置演示负载（含 I/O），供双击直接运行
static std::vector<PCB> demoProcs() {
    std::vector<PCB> procs;
    auto add = [&](const char* pid, int arrival, int cpu1, int ioLen = -1, int cpu2 = 0) {
        PCB p;
        p.pid = pid;
        p.arrival = arrival;
        p.cpu = cpu1 + cpu2;
        p.remaining = p.cpu;
        p.ioAfter = ioLen >= 0 ? cpu1 : -1;
        p.ioLen = ioLen >= 0 ? ioLen : 0;
        procs.push_back(p);
    };
    add("P1", 0, 3, 2, 3);
    add("P2", 1, 2);
    add("P3", 4, 4);
    add("P4", 6, 2, 1, 2);
    return procs;
}

#ifdef _WIN32
// 无参数启动（双击）时拉起同目录的 gui.py
static bool launchGui() {
    wchar_t exePath[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (n == 0 || n == MAX_PATH) return false;

    std::wstring dir(exePath, n);
    size_t slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    dir.erase(slash);

    std::wstring guiPath = dir + L"\\gui.py";
    if (GetFileAttributesW(guiPath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    wchar_t interp[MAX_PATH];
    bool found = false;
    for (const wchar_t* name : {L"pythonw.exe", L"pyw.exe", L"python.exe"}) {
        if (SearchPathW(nullptr, name, nullptr, MAX_PATH, interp, nullptr) > 0) {
            found = true;
            break;
        }
    }
    if (!found) return false;

    std::wstring cmd = L"\"" + std::wstring(interp) + L"\" \"" + guiPath + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
#endif

static std::string levelText(int level) { return level == LEVEL_HIGH ? "高" : "低"; }

static std::string idleText(const SimResult& r) {
    std::string s;
    for (const Segment& seg : r.timeline) {
        if (seg.pid.empty()) {
            s += "[" + std::to_string(seg.begin) + "," + std::to_string(seg.end) + ") ";
        }
    }
    return s.empty() ? "无" : s;
}

static int busyTime(const SimResult& r) {
    int busy = 0;
    for (const PCB& p : r.procs) busy += p.cpu;
    return busy;
}

static void printResult(const SimResult& r, const std::string& title, bool fb) {
    std::printf("=== %s ===\n\n", title.c_str());

    std::printf("进程表:\n");
    for (const PCB& p : r.procs) {
        if (p.ioAfter >= 0) {
            std::printf("  %-6s 到达 %d  CPU %d  I/O %d  CPU %d",
                        p.pid.c_str(), p.arrival, p.ioAfter, p.ioLen,
                        p.cpu - p.ioAfter);
        } else {
            std::printf("  %-6s 到达 %d  CPU %d", p.pid.c_str(), p.arrival, p.cpu);
        }
        if (fb) std::printf("  最终队列 %s", levelText(p.level).c_str());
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
    for (const PCB& p : r.procs) {
        int response = p.start - p.arrival;
        int turnaround = p.finish - p.arrival;
        std::printf("  %-6s 首次响应=%d 就绪等待=%d 完成=%d 周转=%d 带权=%.2f",
                    p.pid.c_str(), response, p.readyWait, p.finish, turnaround,
                    static_cast<double>(turnaround) / p.cpu);
        if (fb) std::printf(" 队列级别=%s", levelText(p.level).c_str());
        std::printf("\n");
    }

    int busy = busyTime(r);
    std::printf("\n  makespan=%d（结束时刻） 切换=%d  CPU 利用率=%.1f%%",
                r.makespan, r.switches,
                r.makespan > 0 ? 100.0 * busy / r.makespan : 0.0);
    if (fb) {
        std::printf("  抢占=%d 降级=%d 提升=%d",
                    r.preemptions, r.demotions, r.promotions);
    }
    std::printf("\n  空闲区间: %s\n", idleText(r).c_str());
}

static void printComparison(const SimResult& rr, const SimResult& fb) {
    std::printf("\n=== 策略对照（同一负载） ===\n");
    std::printf("进程    RR响应 RR等待 RR完成 RR周转 RR带权 | FB响应 FB等待 FB完成 FB周转 FB带权\n");
    for (size_t i = 0; i < rr.procs.size(); ++i) {
        const PCB& a = rr.procs[i];
        const PCB& b = fb.procs[i];
        int aResp = a.start - a.arrival, bResp = b.start - b.arrival;
        int aTurn = a.finish - a.arrival, bTurn = b.finish - b.arrival;
        std::printf("  %-6s %6d %6d %6d %6d %6.2f | %6d %6d %6d %6d %6.2f\n",
                    a.pid.c_str(), aResp, a.readyWait, a.finish, aTurn,
                    static_cast<double>(aTurn) / a.cpu,
                    bResp, b.readyWait, b.finish, bTurn,
                    static_cast<double>(bTurn) / b.cpu);
    }

    std::printf("\n汇总:\n");
    std::printf("  RR  makespan=%d 切换=%d CPU利用率=%.1f%% 空闲=%s\n",
                rr.makespan, rr.switches,
                rr.makespan > 0 ? 100.0 * busyTime(rr) / rr.makespan : 0.0,
                idleText(rr).c_str());
    std::printf("  FB  makespan=%d 切换=%d CPU利用率=%.1f%% 抢占=%d 降级=%d 提升=%d 空闲=%s\n",
                fb.makespan, fb.switches,
                fb.makespan > 0 ? 100.0 * busyTime(fb) / fb.makespan : 0.0,
                fb.preemptions, fb.demotions, fb.promotions,
                idleText(fb).c_str());
}

static void exportStats(const std::string& path,
                        const std::vector<std::pair<std::string, const SimResult*>>& runs,
                        const std::string& paramsNote) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("无法写入导出文件: " + path);

    out << "# CPU 调度模拟器统计导出\n";
    out << "# params: " << paramsNote << "\n";
    out << "strategy,pid,arrival,cpu,first_start,finish,response,ready_wait,"
           "turnaround,weighted_turnaround,final_level\n";
    out << std::fixed << std::setprecision(2);
    for (const auto& run : runs) {
        for (const PCB& p : run.second->procs) {
            int response = p.start - p.arrival;
            int turnaround = p.finish - p.arrival;
            out << run.first << ',' << p.pid << ',' << p.arrival << ',' << p.cpu
                << ',' << p.start << ',' << p.finish << ',' << response << ','
                << p.readyWait << ',' << turnaround << ','
                << static_cast<double>(turnaround) / p.cpu << ',' << p.level << '\n';
        }
    }

    out << "\nstrategy,makespan,switches,cpu_utilization,preemptions,demotions,promotions\n";
    for (const auto& run : runs) {
        const SimResult& r = *run.second;
        out << run.first << ',' << r.makespan << ',' << r.switches << ','
            << (r.makespan > 0 ? 100.0 * busyTime(r) / r.makespan : 0.0) << ','
            << r.preemptions << ',' << r.demotions << ',' << r.promotions << '\n';
    }

    out << "\nstrategy,idle_begin,idle_end\n";
    for (const auto& run : runs) {
        for (const Segment& seg : run.second->timeline) {
            if (seg.pid.empty()) {
                out << run.first << ',' << seg.begin << ',' << seg.end << '\n';
            }
        }
    }
}

static void printUsage(const char* prog) {
    std::printf("用法:\n");
    std::printf("  %s                                   # 无参数启动图形界面\n", prog);
    std::printf("  %s --gui                             # 启动图形界面\n", prog);
    std::printf("  %s [负载文件] [时间片]                  # RR（省略文件则用内置演示负载）\n", prog);
    std::printf("  %s [负载文件] --fb [--q1 n --q2 n --quota n --boost n]\n", prog);
    std::printf("  %s [负载文件] --compare [--slice n] [--q1 n --q2 n --quota n --boost n]\n", prog);
    std::printf("  %s [负载文件] --compare ... --export stats.csv   # 导出统计\n\n", prog);
    std::printf("反馈队列参数默认值：q1=时间片，q2=2*q1，quota=2*q1，boost=q1+1。\n");
    std::printf("示例: %s samples/fb_mixed.txt --fb --q1 2 --q2 2 --quota 2 --boost 2\n", prog);
    std::printf("      %s samples/fb_short_job.txt --compare --q1 2 --q2 4 --quota 2\n", prog);
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    if (argc == 1 && launchGui()) return 0;
#endif

    bool demo = false;

    try {
        std::string path;
        std::string exportPath;
        bool fb = false;
        bool compare = false;
        bool q1Set = false, q2Set = false, quotaSet = false, boostSet = false;
        int slice = 2;
        FBParams fp;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            auto nextInt = [&](const char* name) {
                if (i + 1 >= argc) throw std::runtime_error(std::string(name) + " 缺少参数");
                return std::stoi(argv[++i]);
            };

            if (arg == "--fb") {
                fb = true;
            } else if (arg == "--compare") {
                compare = true;
            } else if (arg == "--slice") {
                slice = nextInt("--slice");
            } else if (arg == "--q1") {
                fp.q1Slice = nextInt("--q1");
                q1Set = true;
            } else if (arg == "--q2") {
                fp.q2Slice = nextInt("--q2");
                q2Set = true;
            } else if (arg == "--quota") {
                fp.quota = nextInt("--quota");
                quotaSet = true;
            } else if (arg == "--boost") {
                fp.boost = nextInt("--boost");
                boostSet = true;
            } else if (arg == "--export") {
                if (i + 1 >= argc) throw std::runtime_error("--export 缺少参数");
                exportPath = argv[++i];
            } else if (arg == "--gui") {
#ifdef _WIN32
                if (launchGui()) return 0;
#endif
                throw std::runtime_error("无法启动 GUI：未找到 gui.py 或 python");
            } else if (arg == "-h" || arg == "--help") {
                printUsage(argv[0]);
                return 0;
            } else if (!arg.empty() && arg[0] == '-') {
                throw std::runtime_error("未知选项: " + arg);
            } else if (path.empty()) {
                path = arg;
            } else {
                slice = std::stoi(arg);
            }
        }

        if (path.empty()) {
            demo = true;
            if (!fb && !compare) compare = true;
            std::printf("（未指定负载文件，使用内置演示负载；用 -h 查看用法）\n\n");
        }

        if (!q1Set) fp.q1Slice = slice;
        if (!q2Set) fp.q2Slice = fp.q1Slice * 2;
        if (!quotaSet) fp.quota = fp.q1Slice * 2;
        if (!boostSet) fp.boost = fp.q1Slice + 1;

        std::vector<PCB> procs = demo ? demoProcs() : loadProcs(path);
        std::string fbTitle =
            "两级反馈队列（Q1 时间片 " + std::to_string(fp.q1Slice) +
            "，Q2 时间片 " + std::to_string(fp.q2Slice) +
            "，高队列配额 " + std::to_string(fp.quota) +
            "，提升阈值 " + std::to_string(fp.boost) + "）";

        std::string fbParamsNote =
            "q1=" + std::to_string(fp.q1Slice) + " q2=" + std::to_string(fp.q2Slice) +
            " quota=" + std::to_string(fp.quota) + " boost=" + std::to_string(fp.boost);

        if (compare) {
            SimResult rr = runRR(procs, slice);
            SimResult fbr = runFeedback(procs, fp);
            printResult(rr, "RR（时间片 " + std::to_string(slice) + "）", false);
            printResult(fbr, fbTitle, true);
            printComparison(rr, fbr);
            if (!exportPath.empty()) {
                exportStats(exportPath, {{"RR", &rr}, {"FB", &fbr}},
                            "RR slice=" + std::to_string(slice) + "; FB " + fbParamsNote);
                std::printf("\n统计已导出: %s\n", exportPath.c_str());
            }
        } else if (fb) {
            SimResult fbr = runFeedback(procs, fp);
            printResult(fbr, fbTitle, true);
            if (!exportPath.empty()) {
                exportStats(exportPath, {{"FB", &fbr}}, "FB " + fbParamsNote);
                std::printf("\n统计已导出: %s\n", exportPath.c_str());
            }
        } else {
            SimResult rr = runRR(procs, slice);
            printResult(rr, "RR（时间片 " + std::to_string(slice) + "）", false);
            if (!exportPath.empty()) {
                exportStats(exportPath, {{"RR", &rr}}, "RR slice=" + std::to_string(slice));
                std::printf("\n统计已导出: %s\n", exportPath.c_str());
            }
        }
    } catch (const std::exception& e) {
        std::printf("出错了: %s\n", e.what());
        return 1;
    }

#ifdef _WIN32
    if (demo && _isatty(_fileno(stdin)) && _isatty(_fileno(stdout))) {
        std::printf("\n按任意键退出...\n");
        std::fflush(stdout);
        std::system("pause >nul");
    }
#endif
    return 0;
}