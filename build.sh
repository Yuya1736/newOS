#!/usr/bin/env bash
set -e
cd "$(dirname "$0")"
# -static 把 C++ 运行库一起打包，避免不同 mingw 的 dll 冲突
g++ -std=c++17 -O2 -Wall -Wextra -static -o newos.exe \
    src/main.cpp src/parser.cpp src/scheduler.cpp
echo "构建完成：newos.exe"