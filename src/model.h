#pragma once

#include <string>
#include <vector>

// 进程状态
enum State { READY, RUNNING, DONE };

// 进程控制块
struct PCB {
    std::string pid;
    int arrival = 0;    // 到达时刻
    int cpu = 0;        // CPU 总需求
    int remaining = 0;  // 剩余 CPU
    State state = READY;
    int start = -1;     // 首次运行时刻
    int finish = -1;    // 完成时刻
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
};