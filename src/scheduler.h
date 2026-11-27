#pragma once

#include "model.h"

#include <vector>

// 先来先服务：按到达顺序一次运行到结束
SimResult runFCFS(std::vector<PCB> procs);