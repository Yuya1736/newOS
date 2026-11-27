#pragma once

#include "model.h"

#include <vector>

// 时间片轮转：就绪队列先进先出，每个进程一次最多跑 slice 个时间单位
// I/O 阻塞的进程会在 I/O 结束时自动唤醒，回到就绪队列
SimResult runRR(std::vector<PCB> procs, int slice);