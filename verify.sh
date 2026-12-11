#!/usr/bin/env bash
# 可重复验收脚本（Git Bash / WSL）。逐条核对时间线，并导出对照统计。
set -u
cd "$(dirname "$0")"

echo "[1/3] 构建"
if ! ./build.sh; then
    echo "构建失败"
    exit 1
fi

pass=0
fail=0

check() {
    local name=$1 expected=$2
    shift 2
    local actual
    actual=$(./newos.exe "$@" | awk '
        /^时间线:/ { in_tl = 1; next }
        in_tl && /^$/ { in_tl = 0 }
        in_tl { sub(/^  /, ""); printf "%s ", $0 }
    ')
    actual=${actual% }
    if [ "$actual" = "$expected" ]; then
        echo "PASS  $name"
        pass=$((pass + 1))
    else
        echo "FAIL  $name"
        echo "  期望: $expected"
        echo "  实际: $actual"
        fail=1
    fi
}

echo
echo "[2/3] 阶段3：RR 与 I/O 时间线"
check "interleave"      "[0,2) P1 [2,4) P2 [4,5) P1 [5,7) P2" samples/interleave.txt 2
check "io_wakeup"       "[0,1) P1 [1,3) 空闲 [3,4) P1" samples/io_wakeup.txt 2
check "multi"           "[0,2) P1 [2,4) P3 [4,6) P1 [6,8) 空闲 [8,11) P2" samples/multi.txt 2
check "order_same_time" "[0,1) P1 [1,2) P2 [2,3) P1 [3,4) P2 [4,6) P1" samples/order_same_time.txt 1
check "multi_io"        "[0,2) P1 [2,3) P2 [3,4) P3 [4,6) P1 [6,7) P3 [7,9) P2" samples/multi_io.txt 2
check "test1"           "[0,2) P1 [2,4) P2 [4,6) P1" samples/test1.txt 2
check "test2"           "[0,1) P1 [1,3) 空闲 [3,4) P1" samples/test2.txt 1

echo
echo "[3/3] 阶段4：两级反馈队列时间线"
check "fb_same_arrival" "[0,2) P1 [2,4) P2 [4,6) P3 [6,8) P1 [8,10) P2 [10,13) P1" \
    samples/fb_same_arrival.txt --fb --q1 2 --q2 3 --quota 4 --boost 10
check "fb_short_job"    "[0,3) P1 [3,5) P2 [5,10) P1" \
    samples/fb_short_job.txt --fb --q1 2 --q2 4 --quota 2 --boost 10
check "fb_idle"         "[0,1) P1 [1,3) 空闲 [3,4) P1" \
    samples/fb_idle.txt --fb --q1 2 --q2 3 --quota 2 --boost 2
check "fb_mixed"        "[0,2) P1 [2,4) P2 [4,6) P1 [6,8) P3 [8,14) P1" \
    samples/fb_mixed.txt --fb --q1 2 --q2 2 --quota 2 --boost 2
check "fb_io_quota"     "[0,2) P1 [2,4) 空闲 [4,5) P1" \
    samples/fb_io_quota.txt --fb --q1 2 --q2 2 --quota 2 --boost 3

echo
echo "[附加] 对照统计导出"
mkdir -p out
./newos.exe samples/fb_short_job.txt --compare --q1 2 --q2 4 --quota 2 --boost 10 \
    --export out/fb_short_job_stats.csv > /dev/null
if [ -s out/fb_short_job_stats.csv ] \
    && grep -q '^RR,P2,3,2,4,6,1,4,3,1.50,1$' out/fb_short_job_stats.csv \
    && grep -q '^FB,P2,3,2,3,5,0,3,2,1.00,1$' out/fb_short_job_stats.csv; then
    echo "PASS  export out/fb_short_job_stats.csv"
    pass=$((pass + 1))
else
    echo "FAIL  export out/fb_short_job_stats.csv"
    fail=1
fi

echo
if [ "$fail" -eq 0 ]; then
    echo "全部通过（$pass 项）"
else
    echo "存在失败项"
fi
exit "$fail"