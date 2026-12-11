#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""CPU 调度模拟器 GUI（tkinter，零第三方依赖）

直接调用 newos.exe 并解析其控制台输出，展示时间线甘特图、逐进程统计、
事件日志；对照模式下并排展示 RR 与两级反馈队列。
"""

import os
import re
import subprocess
import sys
from pathlib import Path
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

ROOT_DIR = Path(__file__).resolve().parent
EXE = ROOT_DIR / "newos.exe"

FONT = ("Microsoft YaHei UI", 10)
FONT_B = ("Microsoft YaHei UI", 10, "bold")
FONT_T = ("Microsoft YaHei UI", 12, "bold")
FONT_S = ("Microsoft YaHei UI", 9)

PALETTE = ["#3b6ea5", "#c07018", "#3f8f4a", "#b5484a", "#5a9c97",
           "#8a5a8f", "#9a8a20", "#7a5a45", "#4b6b8a"]

PRESETS = {
    "samples/rr.txt": dict(mode="rr", slice=2),
    "samples/io.txt": dict(mode="rr", slice=2),
    "samples/basic.txt": dict(mode="rr", slice=2),
    "samples/interleave.txt": dict(mode="rr", slice=2),
    "samples/io_wakeup.txt": dict(mode="rr", slice=2),
    "samples/multi.txt": dict(mode="rr", slice=2),
    "samples/order_same_time.txt": dict(mode="rr", slice=1),
    "samples/multi_io.txt": dict(mode="rr", slice=2),
    "samples/fb_same_arrival.txt": dict(mode="fb", slice=2, q1=2, q2=3, quota=4, boost=10),
    "samples/fb_short_job.txt": dict(mode="compare", slice=2, q1=2, q2=4, quota=2, boost=10),
    "samples/fb_idle.txt": dict(mode="fb", slice=2, q1=2, q2=3, quota=2, boost=2),
    "samples/fb_mixed.txt": dict(mode="fb", slice=2, q1=2, q2=2, quota=2, boost=2),
    "samples/fb_io_quota.txt": dict(mode="fb", slice=2, q1=2, q2=2, quota=2, boost=3),
    "samples/complex_mixed.txt": dict(mode="compare", slice=2, q1=2, q2=4, quota=2, boost=3),
    "samples/complex_idle_io.txt": dict(mode="compare", slice=2, q1=2, q2=4, quota=2, boost=3),
}

PROC_RE = re.compile(
    r"^(?P<pid>\S+)\s+到达\s+(?P<arrival>\d+)\s+CPU\s+(?P<cpu1>\d+)"
    r"(?:\s+I/O\s+(?P<io>\d+)\s+CPU\s+(?P<cpu2>\d+))?"
    r"(?:\s+最终队列\s+(?P<level>\S+))?$"
)
TL_RE = re.compile(r"^\[(?P<b>\d+),(?P<e>\d+)\)\s+(?P<who>\S+)$")
LOG_RE = re.compile(r"^t=(?P<t>\d+)\s+(?P<pid>\S+)\s+(?P<type>[^（]+?)"
                    r"(?:（(?P<note>.*)）)?$")
STAT_RE = re.compile(
    r"^(?P<pid>\S+)\s+首次响应=(?P<resp>-?\d+)\s+就绪等待=(?P<wait>\d+)"
    r"\s+完成=(?P<finish>-?\d+)\s+周转=(?P<turn>\d+)\s+带权=(?P<wt>[\d.]+)"
    r"(?:\s+队列级别=(?P<level>\S+))?$"
)


def decode_bytes(data):
    for enc in ("utf-8", "gbk"):
        try:
            return data.decode(enc)
        except UnicodeDecodeError:
            pass
    return data.decode("utf-8", errors="replace")


def _extract_kv(line):
    """从一行汇总文字里抽取指标。"""
    d = {}
    for key, pattern in (
        ("makespan", r"makespan=(\d+)"),
        ("switches", r"切换=(\d+)"),
        ("cpu", r"CPU\s*利用率=([\d.]+)%"),
        ("preemptions", r"抢占=(\d+)"),
        ("demotions", r"降级=(\d+)"),
        ("promotions", r"提升=(\d+)"),
        ("idle", r"空闲区间:\s*(\S+)|空闲=(\S+)"),
    ):
        m = re.search(pattern, line)
        if m:
            val = m.group(1) if m.group(1) is not None else m.group(2)
            d[key] = float(val) if key == "cpu" else val
    return d


def parse_output(text):
    """把 newos.exe 的控制台输出解析为结果块列表。"""
    blocks, cur, section = [], None, None

    for raw in text.splitlines():
        line = raw.rstrip()
        s = line.strip()

        if s.startswith("=== ") and s.endswith(" ==="):
            title = s[4:-4].strip()
            if title.startswith("策略对照"):
                kind = "compare"
            elif title.startswith("RR"):
                kind = "rr"
            else:
                kind = "fb"
            cur = {"title": title, "kind": kind, "procs": [], "timeline": [],
                   "events": [], "stats": [], "summary": {},
                   "cmp_rows": [], "cmp_sum": {}}
            blocks.append(cur)
            section = None
            continue

        if cur is None or not s:
            continue

        if s == "进程表:":
            section = "procs"
        elif s == "时间线:":
            section = "timeline"
        elif s == "日志:":
            section = "events"
        elif s == "统计:":
            section = "stats"
        elif s.startswith("进程 ") and "RR响应" in s:
            section = "cmp"
        elif s == "汇总:":
            section = "cmp_sum"
        elif section == "procs":
            m = PROC_RE.match(s)
            if m:
                cur["procs"].append({
                    "pid": m.group("pid"), "arrival": int(m.group("arrival")),
                    "cpu1": int(m.group("cpu1")),
                    "io": int(m.group("io")) if m.group("io") else None,
                    "cpu2": int(m.group("cpu2")) if m.group("cpu2") else None,
                    "level": m.group("level"),
                })
        elif section == "timeline":
            m = TL_RE.match(s)
            if m:
                cur["timeline"].append({
                    "begin": int(m.group("b")), "end": int(m.group("e")),
                    "pid": m.group("who"),
                })
        elif section == "events":
            m = LOG_RE.match(s)
            if m:
                cur["events"].append({
                    "t": int(m.group("t")), "pid": m.group("pid"),
                    "type": m.group("type").strip(), "note": m.group("note"),
                })
        elif section == "stats":
            if s.startswith("makespan="):
                cur["summary"].update(_extract_kv(s))
            elif s.startswith("空闲区间:"):
                m = re.match(r"^空闲区间:\s*(.*)$", s)
                cur["summary"]["idle"] = m.group(1).strip()
            else:
                m = STAT_RE.match(s)
                if m:
                    cur["stats"].append({
                        "pid": m.group("pid"), "resp": int(m.group("resp")),
                        "wait": int(m.group("wait")), "finish": int(m.group("finish")),
                        "turn": int(m.group("turn")), "wt": float(m.group("wt")),
                        "level": m.group("level"),
                    })
        elif section == "cmp":
            tokens = [t for t in s.split() if t != "|"]
            if len(tokens) >= 11:
                nums = tokens[1:11]
                cur["cmp_rows"].append({
                    "pid": tokens[0],
                    "rr": [int(nums[0]), int(nums[1]), int(nums[2]), int(nums[3]), float(nums[4])],
                    "fb": [int(nums[5]), int(nums[6]), int(nums[7]), int(nums[8]), float(nums[9])],
                })
        elif section == "cmp_sum":
            tokens = s.split()
            if tokens and tokens[0] in ("RR", "FB"):
                cur["cmp_sum"][tokens[0]] = _extract_kv(s)

    return blocks


def nice_step(max_t, target=12):
    raw = max(1, -(-max_t // target))
    for c in (1, 2, 5, 10, 20, 25, 50, 100, 200, 500, 1000):
        if c >= raw:
            return c
    return raw


def summary_parts(s):
    parts = []
    if "makespan" in s:
        parts.append(f"makespan={s['makespan']}")
    if "switches" in s:
        parts.append(f"切换={s['switches']}")
    if "cpu" in s:
        parts.append(f"CPU利用率={s['cpu']:.1f}%")
    for key, label in (("preemptions", "抢占"), ("demotions", "降级"), ("promotions", "提升")):
        if key in s:
            parts.append(f"{label}={s[key]}")
    if "idle" in s:
        parts.append(f"空闲={s['idle']}")
    return "  ".join(parts)


class GanttCanvas(ttk.Frame):
    """时间线甘特图，随窗口宽度自适应。"""

    def __init__(self, master, segments, set_status, height=110, title=None):
        super().__init__(master)
        self.segments = segments
        self.set_status = set_status
        if title:
            ttk.Label(self, text=title, font=FONT_B).pack(anchor="w")
        self.canvas = tk.Canvas(self, height=height, bg="white",
                                highlightthickness=1, highlightbackground="#c8c8c8")
        self.canvas.pack(fill="x", pady=(2, 4))
        self.canvas.bind("<Configure>", lambda e: self._draw())
        self.canvas.bind("<Motion>", self._hover)
        self.canvas.bind("<Leave>", lambda e: self.set_status("就绪"))
        self._geom = None

    def _draw(self):
        c = self.canvas
        c.delete("all")
        w, h = c.winfo_width(), c.winfo_height()
        if w < 60 or h < 50:
            return
        segs = self.segments
        max_t = max((s["end"] for s in segs), default=0) or 1
        ml, mr, mt, mb = 52, 24, 12, 34
        uw = max(10, w - ml - mr)
        step = nice_step(max_t)

        for t in range(0, max_t + 1, step):
            x = ml + uw * t / max_t
            c.create_line(x, mt, x, h - mb, fill="#e3e3e3")
            c.create_text(x, h - mb + 12, text=str(t), font=FONT_S, fill="#555")

        lane_top, lane_bot = mt + 8, h - mb - 10
        pids = []
        for s in segs:
            if s["pid"] != "空闲" and s["pid"] not in pids:
                pids.append(s["pid"])
        colors = {p: PALETTE[i % len(PALETTE)] for i, p in enumerate(pids)}

        for s in segs:
            x0 = ml + uw * s["begin"] / max_t
            x1 = ml + uw * s["end"] / max_t
            idle = s["pid"] == "空闲"
            fill = "#ededed" if idle else colors.get(s["pid"], "#888888")
            c.create_rectangle(x0, lane_top, x1, lane_bot, fill=fill,
                               outline="white", width=2)
            if x1 - x0 >= 26:
                c.create_text((x0 + x1) / 2, (lane_top + lane_bot) / 2,
                              text=s["pid"], font=FONT_S,
                              fill="#777777" if idle else "white")

        c.create_text(ml - 8, (lane_top + lane_bot) / 2, text="CPU",
                      anchor="e", font=FONT_S, fill="#555")
        self._geom = (ml, uw, max_t)

    def _hover(self, event):
        if not self._geom:
            return
        ml, uw, max_t = self._geom
        if not (ml <= event.x <= ml + uw):
            return
        t = min(max_t - 1e-6, max(0.0, (event.x - ml) * max_t / uw))
        for s in self.segments:
            if s["begin"] <= t < s["end"]:
                self.set_status(f"时间 [{s['begin']},{s['end']})：{s['pid']}")
                return


class ResultView(ttk.Frame):
    """单个策略的展示页：甘特图 + 统计表 + 事件日志。"""

    def __init__(self, master, block, set_status):
        super().__init__(master, padding=6)
        self.block = block
        ttk.Label(self, text=block["title"], font=FONT_T).pack(anchor="w")
        GanttCanvas(self, block["timeline"], set_status).pack(fill="x")

        mid = ttk.Frame(self)
        mid.pack(fill="both", expand=True, pady=(2, 4))

        lf = ttk.LabelFrame(mid, text="逐进程统计", padding=4)
        lf.pack(side="left", fill="both", expand=True)

        cols = ("pid", "arrival", "cpu", "resp", "wait", "finish", "turn", "wt", "level")
        heads = ("进程", "到达", "CPU", "首次响应", "就绪等待", "完成", "周转", "带权", "最终队列")
        widths = (64, 56, 56, 80, 80, 56, 56, 56, 76)
        self.summary_var = tk.StringVar(value=summary_parts(block["summary"]))
        ttk.Label(lf, textvariable=self.summary_var, font=FONT_B,
                  anchor="w", justify="left").pack(side="bottom", fill="x", pady=(4, 0))

        table = ttk.Frame(lf)
        table.pack(side="top", fill="both", expand=True)
        self.tree = ttk.Treeview(table, columns=cols, show="headings", height=7)
        for col, head, wd in zip(cols, heads, widths):
            self.tree.heading(col, text=head)
            self.tree.column(col, width=wd, anchor="center", stretch=True)
        tsb = ttk.Scrollbar(table, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=tsb.set)
        self.tree.pack(side="left", fill="both", expand=True)
        tsb.pack(side="right", fill="y")

        rf = ttk.LabelFrame(mid, text="事件日志", padding=4)
        rf.pack(side="right", fill="both", padx=(6, 0))
        self.log = tk.Text(rf, width=44, height=10, font=FONT_S, wrap="word", bg="#fafafa")
        lsb = ttk.Scrollbar(rf, orient="vertical", command=self.log.yview)
        self.log.configure(yscrollcommand=lsb.set)
        self.log.pack(side="left", fill="both", expand=True)
        lsb.pack(side="right", fill="y")

        self._fill()

    def _fill(self):
        stats_by_pid = {s["pid"]: s for s in self.block["stats"]}
        for p in self.block["procs"]:
            st = stats_by_pid.get(p["pid"], {})
            cpu = p["cpu1"] + (p["cpu2"] or 0)
            self.tree.insert("", "end", values=(
                p["pid"], p["arrival"], cpu,
                st.get("resp", "-"), st.get("wait", "-"), st.get("finish", "-"),
                st.get("turn", "-"), f"{st['wt']:.2f}" if "wt" in st else "-",
                p["level"] or "-",
            ))

        for e in self.block["events"]:
            note = f"（{e['note']}）" if e["note"] else ""
            self.log.insert("end", f"t={e['t']:<3} {e['pid']:<6} {e['type']}{note}\n")
        self.log.configure(state="disabled")


class CompareView(ttk.Frame):
    """RR 与反馈队列的对照页。"""

    def __init__(self, master, block, rr_block, fb_block, set_status):
        super().__init__(master, padding=6)
        ttk.Label(self, text=block["title"], font=FONT_T).pack(anchor="w")
        if rr_block:
            GanttCanvas(self, rr_block["timeline"], set_status,
                        height=84, title="RR 时间线").pack(fill="x")
        if fb_block:
            GanttCanvas(self, fb_block["timeline"], set_status,
                        height=84, title="反馈队列 时间线").pack(fill="x", pady=(2, 4))

        sf = ttk.LabelFrame(self, text="逐进程对照", padding=4)
        sf.pack(fill="both", expand=True)
        cols = ("pid", "rr_resp", "rr_wait", "rr_finish", "rr_turn", "rr_wt",
                "fb_resp", "fb_wait", "fb_finish", "fb_turn", "fb_wt")
        heads = ("进程", "RR响应", "RR等待", "RR完成", "RR周转", "RR带权",
                 "FB响应", "FB等待", "FB完成", "FB周转", "FB带权")
        tree = ttk.Treeview(sf, columns=cols, show="headings", height=6)
        for col, head in zip(cols, heads):
            tree.heading(col, text=head)
            tree.column(col, width=72, anchor="center", stretch=True)
        tsb = ttk.Scrollbar(sf, orient="vertical", command=tree.yview)
        tree.configure(yscrollcommand=tsb.set)
        tree.pack(side="left", fill="both", expand=True)
        tsb.pack(side="right", fill="y")

        for row in block["cmp_rows"]:
            tree.insert("", "end", values=(
                row["pid"],
                row["rr"][0], row["rr"][1], row["rr"][2], row["rr"][3], f"{row['rr'][4]:.2f}",
                row["fb"][0], row["fb"][1], row["fb"][2], row["fb"][3], f"{row['fb'][4]:.2f}",
            ))

        lines = []
        for strat in ("RR", "FB"):
            if strat in block["cmp_sum"]:
                lines.append(f"{strat:<3} " + summary_parts(block["cmp_sum"][strat]))
        ttk.Label(self, text="\n".join(lines), font=FONT_B,
                  anchor="w", justify="left").pack(fill="x", pady=(4, 0))


class App:
    def __init__(self, master):
        self.master = master
        master.title("CPU 调度模拟器 — GUI")
        master.geometry("1180x820")
        master.minsize(920, 660)

        self.status = tk.StringVar(value="就绪")
        self.last_blocks = []
        self._loading = False

        self.mode_var = tk.StringVar(value="compare")
        self.sample_var = tk.StringVar()
        self.slice_var = tk.IntVar(value=2)
        self.q1_var = tk.IntVar(value=2)
        self.q2_var = tk.IntVar(value=4)
        self.quota_var = tk.IntVar(value=2)
        self.boost_var = tk.IntVar(value=10)
        self.export_var = tk.BooleanVar(value=False)
        self.export_path_var = tk.StringVar(value="out/gui_stats.csv")

        self._build_controls()
        ttk.Separator(master, orient="horizontal").pack(fill="x")
        ttk.Label(master, textvariable=self.status, anchor="w",
                  relief="sunken", padding=(6, 2)).pack(fill="x", side="bottom")
        self.nb = ttk.Notebook(master)
        self.nb.pack(fill="both", expand=True, padx=6, pady=4)

        samples = sorted(p.name for p in (ROOT_DIR / "samples").glob("*.txt"))
        self.sample_box["values"] = [f"samples/{n}" for n in samples]
        default = "samples/fb_short_job.txt"
        self.sample_var.set(default if default in self.sample_box["values"]
                            else (self.sample_box["values"][0] if samples else ""))
        self._apply_preset()
        self._sync_mode()

        master.bind("<F5>", lambda e: self.run_now())
        master.after(250, self.run_now)

    # ---------- 控件 ----------
    def _spin(self, parent, var):
        return tk.Spinbox(parent, from_=1, to=99, width=4, textvariable=var,
                          justify="center", font=FONT)

    def _build_controls(self):
        bar = ttk.Frame(self.master, padding=(8, 6))
        bar.pack(fill="x", side="top")

        ttk.Label(bar, text="负载文件").grid(row=0, column=0, sticky="w")
        self.sample_box = ttk.Combobox(bar, textvariable=self.sample_var,
                                       width=36, state="readonly")
        self.sample_box.grid(row=0, column=1, sticky="w", padx=4)
        self.sample_box.bind("<<ComboboxSelected>>", self._on_sample)
        ttk.Button(bar, text="浏览…", command=self._browse).grid(row=0, column=2)

        ttk.Label(bar, text="模式").grid(row=1, column=0, sticky="w", pady=(6, 0))
        modes = ttk.Frame(bar)
        modes.grid(row=1, column=1, sticky="w", padx=4, pady=(6, 0))
        for text, value in (("RR 时间片轮转", "rr"),
                            ("两级反馈队列", "fb"),
                            ("RR / FB 对照", "compare")):
            ttk.Radiobutton(modes, text=text, value=value,
                            variable=self.mode_var, command=self._sync_mode).pack(side="left")

        params = ttk.Frame(bar)
        params.grid(row=2, column=0, columnspan=3, sticky="w", pady=(6, 0))
        ttk.Label(params, text="时间片").pack(side="left")
        self.slice_spin = self._spin(params, self.slice_var)
        self.slice_spin.pack(side="left", padx=(2, 10))
        ttk.Label(params, text="q1").pack(side="left")
        self.q1_spin = self._spin(params, self.q1_var)
        self.q1_spin.pack(side="left", padx=(2, 8))
        ttk.Label(params, text="q2").pack(side="left")
        self.q2_spin = self._spin(params, self.q2_var)
        self.q2_spin.pack(side="left", padx=(2, 8))
        ttk.Label(params, text="配额").pack(side="left")
        self.quota_spin = self._spin(params, self.quota_var)
        self.quota_spin.pack(side="left", padx=(2, 8))
        ttk.Label(params, text="提升阈值").pack(side="left")
        self.boost_spin = self._spin(params, self.boost_var)
        self.boost_spin.pack(side="left", padx=(2, 12))

        ttk.Checkbutton(params, text="导出 CSV", variable=self.export_var,
                        command=self._sync_export).pack(side="left")
        self.export_entry = ttk.Entry(params, textvariable=self.export_path_var, width=22)
        self.export_entry.pack(side="left", padx=(4, 0))
        self.export_entry.configure(state="disabled")

        ttk.Button(bar, text="运行 (F5)", command=self.run_now).grid(
            row=0, column=3, rowspan=3, padx=(16, 0), sticky="ns")

        bar.columnconfigure(1, weight=1)

    def _sync_mode(self):
        mode = self.mode_var.get()
        state = "normal" if mode in ("fb", "compare") else "disabled"
        for spin in (self.q1_spin, self.q2_spin, self.quota_spin, self.boost_spin):
            spin.configure(state=state)
        self.slice_spin.configure(state="disabled" if mode == "fb" else "normal")

    def _sync_export(self):
        self.export_entry.configure(
            state="normal" if self.export_var.get() else "disabled")

    def _on_sample(self, _event=None):
        self._apply_preset()
        self._sync_mode()

    def _apply_preset(self):
        preset = PRESETS.get(self.sample_var.get())
        if not preset:
            return
        self._loading = True
        try:
            self.mode_var.set(preset["mode"])
            self.slice_var.set(preset["slice"])
            if "q1" in preset:
                self.q1_var.set(preset["q1"])
                self.q2_var.set(preset["q2"])
                self.quota_var.set(preset["quota"])
                self.boost_var.set(preset["boost"])
        finally:
            self._loading = False

    def _browse(self):
        path = filedialog.askopenfilename(
            title="选择负载文件", initialdir=str(ROOT_DIR / "samples"),
            filetypes=[("负载文件", "*.txt"), ("所有文件", "*.*")])
        if not path:
            return
        p = Path(path)
        try:
            rel = p.relative_to(ROOT_DIR).as_posix()
        except ValueError:
            rel = p.as_posix()
        vals = list(self.sample_box["values"])
        if rel not in vals:
            vals.append(rel)
            self.sample_box["values"] = vals
        self.sample_var.set(rel)
        self._apply_preset()
        self._sync_mode()

    # ---------- 运行 ----------
    def run_now(self):
        sample = self.sample_var.get().strip()
        if not sample:
            return
        path = Path(sample)
        if not path.is_absolute():
            path = ROOT_DIR / path
        if not path.exists():
            messagebox.showerror("找不到文件", f"负载文件不存在：\n{path}")
            return
        if not EXE.exists():
            messagebox.showerror("找不到程序",
                                 f"newos.exe 不存在，请先运行 build.bat 构建：\n{EXE}")
            return

        mode = self.mode_var.get()
        args = [str(EXE), str(path)]
        if mode == "rr":
            args.append(str(self.slice_var.get()))
        elif mode == "fb":
            args += ["--fb", "--q1", str(self.q1_var.get()),
                     "--q2", str(self.q2_var.get()),
                     "--quota", str(self.quota_var.get()),
                     "--boost", str(self.boost_var.get())]
        else:
            args += ["--compare", "--slice", str(self.slice_var.get()),
                     "--q1", str(self.q1_var.get()),
                     "--q2", str(self.q2_var.get()),
                     "--quota", str(self.quota_var.get()),
                     "--boost", str(self.boost_var.get())]

        export_path = None
        if self.export_var.get():
            export_path = self.export_path_var.get().strip() or "out/gui_stats.csv"
            args += ["--export", export_path]

        kwargs = {}
        if os.name == "nt":
            kwargs["creationflags"] = 0x08000000  # CREATE_NO_WINDOW
        try:
            proc = subprocess.run(args, cwd=str(ROOT_DIR),
                                  capture_output=True, **kwargs)
        except OSError as exc:
            messagebox.showerror("启动失败", f"{exc}\n\n命令：\n{args}")
            return

        out = decode_bytes(proc.stdout)
        err = decode_bytes(proc.stderr)
        if proc.returncode != 0:
            messagebox.showerror("模拟器出错", f"{out}{err}\n\n命令：\n{args}")
            return

        blocks = parse_output(out)
        if not blocks:
            messagebox.showerror("解析失败", "没有从输出中解析到结果。\n\n" + out[:400])
            return

        self.last_blocks = blocks
        self._populate(blocks, out)
        if export_path:
            self.status.set(f"已导出统计：{export_path}")
        else:
            self.status.set("运行完成")

    def _populate(self, blocks, raw_text):
        for tab_id in self.nb.tabs():
            self.nb.forget(tab_id)

        rr_block = next((b for b in blocks if b["kind"] == "rr"), None)
        fb_block = next((b for b in blocks if b["kind"] == "fb"), None)

        for block in blocks:
            if block["kind"] in ("rr", "fb"):
                view = ResultView(self.nb, block, self.status.set)
                self.nb.add(view, text=block["title"])
            elif block["kind"] == "compare":
                view = CompareView(self.nb, block, rr_block, fb_block, self.status.set)
                self.nb.add(view, text="策略对照")

        raw = tk.Frame(self.nb)
        text = tk.Text(raw, wrap="none", font=("Consolas", 9), bg="#fafafa")
        ysb = ttk.Scrollbar(raw, orient="vertical", command=text.yview)
        xsb = ttk.Scrollbar(raw, orient="horizontal", command=text.xview)
        text.configure(yscrollcommand=ysb.set, xscrollcommand=xsb.set)
        text.grid(row=0, column=0, sticky="nsew")
        ysb.grid(row=0, column=1, sticky="ns")
        xsb.grid(row=1, column=0, sticky="ew")
        raw.rowconfigure(0, weight=1)
        raw.columnconfigure(0, weight=1)
        text.insert("end", raw_text)
        text.configure(state="disabled")
        self.nb.add(raw, text="原始输出")

        if self.nb.tabs():
            self.nb.select(0)


def main():
    try:
        root = tk.Tk()
        App(root)
        if "--smoke" in sys.argv:
            root.after(1200, root.destroy)
        root.mainloop()
    except Exception:
        import traceback
        log = ROOT_DIR / "out" / "gui_crash.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        log.write_text(traceback.format_exc(), encoding="utf-8")
        raise


if __name__ == "__main__":
    main()