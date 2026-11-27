#pragma once

#include "model.h"

#include <string>
#include <vector>

// 读取负载文件，每行 pid,到达时刻,CPU
std::vector<PCB> loadProcs(const std::string& path);