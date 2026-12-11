#pragma once

#include <string>
#include <vector>

// 进程状态
enum State { READY, RUNNING, BLOCKED, DONE };

// 队列级别：1 高队列，2 低队列
constexpr int LEVEL_HIGH = 1;
constexpr int LEVEL_LOW = 2;

// 进程控制块
struct PCB {
    std::string pid;
    int arrival = 0;      // 到达时刻
    int cpu = 0;          // CPU 总需求
    int remaining = 0;    // 剩余 CPU
    State state = READY;
    int start = -1;       // 首次运行时刻
    int finish = -1;      // 完成时刻

    int ioAfter = -1;     // 用掉这么多 CPU 后去做 I/O，-1 表示没有 I/O
    int ioLen = 0;        // I/O 时长
    int cpuUsed = 0;      // 已经用掉的 CPU
    int ioDone = 0;       // 是否已经做过 I/O
    int ioFinish = -1;    // I/O 结束（唤醒）时刻

    int level = LEVEL_HIGH;  // 队列级别：1 高队列，2 低队列
    int highUsed = 0;     // 在高队列累计用掉的 CPU
    int q2Wait = 0;       // 在低队列连续等待的时间
    int readyWait = 0;    // 累计处于就绪状态的时间
};

// 日志：时刻、进程、事件类型、说明
struct Event {
    int time = 0;
    std::string pid;
    std::string type;
    std::string note;
};

// 时间线：pid 为空表示 CPU 空闲
struct Segment {
    int begin = 0;
    int end = 0;
    std::string pid;
};

// 一次模拟的结果
struct SimResult {
    std::vector<PCB> procs;
    std::vector<Segment> timeline;
    std::vector<Event> events;
    int makespan = 0;
    int switches = 0;     // 上下文切换次数（换到另一个进程）
    int preemptions = 0;  // 高队列抢占低队列的次数
    int demotions = 0;    // 高队列配额耗尽降级次数
    int promotions = 0;   // 低队列等待超阈值提升次数
};