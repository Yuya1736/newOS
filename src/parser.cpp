#include "parser.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

// 每行：pid,到达时刻,CPU[,I/O 前 CPU 用量,I/O 时长]
// 后两个字段可选，不写就表示这个进程不需要 I/O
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
        p.cpu = std::stoi(parts[2]);
        p.remaining = p.cpu;
        if (!parts[3].empty()) p.ioAfter = std::stoi(parts[3]);
        if (!parts[4].empty()) p.ioLen = std::stoi(parts[4]);
        procs.push_back(p);
    }
    return procs;
}