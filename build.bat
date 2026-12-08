@echo off
cd /d "%~dp0"
rem -static 把 C++ 运行库一起打包，避免不同 mingw 的 dll 冲突
g++ -std=c++17 -O2 -Wall -Wextra -static -o newos.exe src\main.cpp src\parser.cpp src\scheduler.cpp
if errorlevel 1 exit /b 1
echo 构建完成：newos.exe
