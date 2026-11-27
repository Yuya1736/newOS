#include "parser.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

// 每行：pid,到达时刻,CPU1[,I/O 时长,CPU2]
// 按执行顺序排列：CPU1 -> I/O -> CPU2；后两个字段不写就表示后面没有 I/O 和 CPU2
std::vector<PCB> loadProcs(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("无法打开文件: " + path);

    std::vector<PCB> procs;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        std::stringstream ss(line);
        std::string parts[5];
        for (std::string& part : parts) std::getline(ss, part, ',');

        PCB p;
        p.pid = parts[0];
        p.arrival = std::stoi(parts[1]);
        int cpu1 = std::stoi(parts[2]);
        p.ioAfter = cpu1;              // 第一段 CPU
        p.cpu = cpu1;
        if (!parts[3].empty() && !parts[4].empty()) {
            p.ioLen = std::stoi(parts[3]);
            p.cpu += std::stoi(parts[4]);   // 第二段 CPU
        } else {
            p.ioAfter = -1;            // 后面没有 I/O
        }
        p.remaining = p.cpu;
        procs.push_back(p);
    }
    return procs;
}