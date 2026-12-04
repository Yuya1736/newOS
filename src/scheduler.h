#pragma once

#include "model.h"

#include <vector>

// 时间片轮转：就绪队列先进先出，每个进程一次最多跑 slice 个时间单位
// I/O 阻塞的进程会在 I/O 结束时自动唤醒，回到就绪队列
SimResult runRR(std::vector<PCB> procs, int slice);

// 两级反馈队列参数
struct FBParams {
    int q1Slice = 2;   // 高队列时间片
    int q2Slice = 4;   // 低队列时间片
    int quota = 4;     // 高队列累计 CPU 配额，用尽后降级
    int boost = 3;     // 低队列等待阈值，达到后提升
};

// 两级反馈队列：
// - 新进程进入高队列；高队列可抢占正在运行的低队列进程；两队列内均按 RR；
// - 高队列累计 CPU 用满 quota 时降级到低队列，提升时配额重置；
// - 低队列连续等待达到 boost 时提升到高队列；
// - I/O 唤醒后回到阻塞前所在队列的队尾。
SimResult runFeedback(std::vector<PCB> procs, FBParams params);