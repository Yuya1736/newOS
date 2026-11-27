#include "parser.h"

#include <fstream>
#include <sstream>
#include <stdexcept>

std::vector<PCB> loadProcs(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("无法打开文件: " + path);

    std::vector<PCB> procs;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        std::stringstream ss(line);
        std::string pid, arrival, cpu;
        std::getline(ss, pid, ',');
        std::getline(ss, arrival, ',');
        std::getline(ss, cpu, ',');

        PCB p;
        p.pid = pid;
        p.arrival = std::stoi(arrival);
        p.cpu = std::stoi(cpu);
        p.remaining = p.cpu;
        procs.push_back(p);
    }
    return procs;
}