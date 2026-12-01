"""BikeComputer PC tool: protocol console, trip download/CSV, speed curve.

Requires pyserial for live serial use (pip install pyserial). Offline features
(CSV, plot, protocol self test) work with the standard library plus Pillow.

Usage:
    python bike_tool.py                # GUI
    python bike_tool.py --selftest     # codec checks
    python bike_tool.py --demo out.png # render a synthetic speed plot
"""
from __future__ import annotations

import argparse
import csv
import datetime as dt
import os
import queue
import sys
import threading
import time
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import bike_protocol as bp

try:
    import serial
    from serial.tools import list_ports
except Exception:  # pragma: no cover - optional dependency
    serial = None
    list_ports = None

try:
    from PIL import Image, ImageDraw
except Exception:  # pragma: no cover
    Image = None


# --------------------------------------------------------------------------- #
# serial link
# --------------------------------------------------------------------------- #

class Link:
    def __init__(self) -> None:
        self.port = None
        self.q: queue.Queue = queue.Queue()
        self.parser = bp.Parser()
        self.seq = 0
        self.running = False
        self.thread = None

    def open(self, name: str, baud: int = 115200) -> None:
        if serial is None:
            raise RuntimeError("pyserial 未安装: pip install pyserial")
        self.port = serial.Serial(name, baud, timeout=0.05)
        self.running = True
        self.thread = threading.Thread(target=self._reader, daemon=True)
        self.thread.start()

    def close(self) -> None:
        self.running = False
        if self.port is not None:
            try:
                self.port.close()
            except Exception:
                pass
        self.port = None

    def _reader(self) -> None:
        while self.running and self.port is not None:
            try:
                data = self.port.read(256)
            except Exception as exc:  # disconnected
                self.q.put(("error", str(exc)))
                break
            if data:
                for frame in self.parser.feed(data):
                    self.q.put(("frame", frame))

    def send(self, cmd: int, payload: bytes = b"") -> int:
        if self.port is None:
            raise RuntimeError("未连接")
        self.seq = (self.seq + 1) & 0xFF
        self.port.write(bp.encode(cmd, self.seq, payload))
        return self.seq


# --------------------------------------------------------------------------- #
# CSV / plot
# --------------------------------------------------------------------------- #

def write_csv(path: str, trip: dict, points: list[dict]) -> None:
    with open(path, "w", newline="", encoding="utf-8-sig") as f:
        w = csv.writer(f)
        w.writerow(["trip_slot", trip["slot"], "start_utc", trip["start_utc"]])
        w.writerow(["distance_m", trip["distance_m"], "moving_s", trip["moving_s"],
                    "points", trip["points"]])
        w.writerow(["index", "t_offset_s", "utc", "lat", "lon", "speed_kmh", "flags"])
        start = trip["start_utc"] or 0
        for p in points:
            w.writerow([p["index"], p["t"], start + p["t"] if start else "",
                        f"{p['lat']:.7f}", f"{p['lon']:.7f}", f"{p['speed']:.2f}", p["flags"]])


def plot_points(points: list[dict], path: str, title: str = "速度曲线") -> None:
    if Image is None:
        raise RuntimeError("需要 Pillow 才能导出图片")
    W, H = 900, 420
    img = Image.new("RGB", (W, H), (11, 18, 32))
    d = ImageDraw.Draw(img)
    margin = (60, 40, 30, 50)
    x0, y0 = margin[0], margin[1]
    x1, y1 = W - margin[2], H - margin[3]
    d.rectangle([x0, y0, x1, y1], outline=(45, 66, 99))

    speeds = [p["speed"] for p in points] or [0.0]
    vmax = max(5.0, max(speeds) * 1.1)
    for i in range(6):
        y = y1 - (y1 - y0) * i / 5
        d.line([x0, y, x1, y], fill=(25, 38, 62))
        d.text((8, y - 6), f"{vmax * i / 5:5.1f}", fill=(147, 163, 184))

    if len(points) > 1:
        n = len(points)
        xy = []
        for i, p in enumerate(points):
            x = x0 + (x1 - x0) * i / (n - 1)
            y = y1 - (y1 - y0) * min(p["speed"], vmax) / vmax
            xy.append((x, y))
        d.line(xy, fill=(34, 211, 238), width=2)
        d.ellipse([xy[0][0] - 4, xy[0][1] - 4, xy[0][0] + 4, xy[0][1] + 4], fill=(34, 197, 94))
        d.ellipse([xy[-1][0] - 4, xy[-1][1] - 4, xy[-1][0] + 4, xy[-1][1] + 4], fill=(239, 68, 68))

    d.text((x0, 14), title, fill=(229, 231, 235))
    d.text((x0, H - 32), f"点: {len(points)}   时间轴: 相对起点(秒)", fill=(147, 163, 184))
    img.save(path)
    print("wrote", path)


def demo_points(n: int = 240) -> list[dict]:
    import math
    pts = []
    for i in range(n):
        t = i
        base = 18 + 9 * math.sin(i / 28.0) + 4 * math.sin(i / 7.0)
        speed = max(0.0, base + (3.0 if 100 < i < 140 else 0.0))
        pts.append({"index": i, "t": t, "lat": 31.20576 + 0.00002 * i,
                    "lon": 121.390945 + 0.00003 * math.sin(i / 30.0),
                    "speed": round(speed, 2), "flags": 1})
    return pts


# --------------------------------------------------------------------------- #
# GUI
# --------------------------------------------------------------------------- #

class App(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        self.title("BikeComputer 上位机 V1.0")
        self.geometry("1060x680")
        self.configure(bg="#0b1220")
        self.link = Link()
        self.status: dict = {}
        self.trips: list[dict] = []
        self.points: list[dict] = []
        self.current_trip: dict | None = None
        self._build()
        self.after(50, self._poll)

    def _style(self) -> None:
        s = ttk.Style(self)
        try:
            s.theme_use("clam")
        except tk.TclError:
            pass
        s.configure("TFrame", background="#0b1220")
        s.configure("TLabel", background="#0b1220", foreground="#e5e7eb")
        s.configure("Dim.TLabel", background="#0b1220", foreground="#93a3b8")
        s.configure("Big.TLabel", background="#0b1220", foreground="#e5e7eb",
                    font=("Consolas", 44, "bold"))
        s.configure("TButton", background="#16233a", foreground="#e5e7eb")
        s.configure("Treeview", background="#16233a", fieldbackground="#16233a",
                    foreground="#e5e7eb", rowheight=24)
        s.configure("Treeview.Heading", background="#1e2f4c", foreground="#e5e7eb")

    def _build(self) -> None:
        self._style()
        top = tk.Frame(self, bg="#16233a", height=52)
        top.pack(fill="x")
        tk.Label(top, text="BikeComputer", bg="#16233a", fg="#22d3ee",
                 font=("Microsoft YaHei", 14, "bold")).pack(side="left", padx=14)
        self.port_var = tk.StringVar()
        self.ports = ttk.Combobox(top, textvariable=self.port_var, width=12, values=self._ports())
        self.ports.pack(side="left", padx=6)
        ttk.Button(top, text="刷新", command=self._refresh_ports).pack(side="left")
        self.btn_connect = ttk.Button(top, text="连接", command=self._toggle)
        self.btn_connect.pack(side="left", padx=6)
        self.lbl_link = tk.Label(top, text="未连接", bg="#16233a", fg="#ef4444")
        self.lbl_link.pack(side="left", padx=8)
        self.lbl_time = tk.Label(top, text="", bg="#16233a", fg="#93a3b8")
        self.lbl_time.pack(side="right", padx=14)

        body = ttk.Frame(self)
        body.pack(fill="both", expand=True, padx=12, pady=10)

        left = ttk.Frame(body)
        left.pack(side="left", fill="y")
        self.speed_lbl = ttk.Label(left, text="--.-", style="Big.TLabel")
        self.speed_lbl.pack(anchor="w")
        ttk.Label(left, text="km/h", style="Dim.TLabel").pack(anchor="w")
        self.state_lbl = ttk.Label(left, text="状态: -", style="TLabel")
        self.state_lbl.pack(anchor="w", pady=(6, 0))
        self.gps_lbl = ttk.Label(left, text="定位: -", style="TLabel")
        self.gps_lbl.pack(anchor="w")
        self.dist_lbl = ttk.Label(left, text="距离: -", style="TLabel")
        self.dist_lbl.pack(anchor="w")
        self.time_lbl = ttk.Label(left, text="时间: -", style="TLabel")
        self.time_lbl.pack(anchor="w")
        self.env_lbl = ttk.Label(left, text="环境: -", style="TLabel")
        self.env_lbl.pack(anchor="w")

        ttk.Separator(left, orient="horizontal").pack(fill="x", pady=10)
        ttk.Button(left, text="开始", command=lambda: self._cmd(bp.CMD_START_TRIP)).pack(fill="x", pady=2)
        ttk.Button(left, text="暂停", command=lambda: self._cmd(bp.CMD_PAUSE_TRIP)).pack(fill="x", pady=2)
        ttk.Button(left, text="继续", command=lambda: self._cmd(bp.CMD_RESUME_TRIP)).pack(fill="x", pady=2)
        ttk.Button(left, text="结束", command=lambda: self._cmd(bp.CMD_STOP_TRIP)).pack(fill="x", pady=2)
        ttk.Button(left, text="刷新历史", command=self._list_trips).pack(fill="x", pady=(10, 2))
        ttk.Button(left, text="读取全部点", command=self._read_all).pack(fill="x", pady=2)
        ttk.Button(left, text="导出 CSV", command=self._export_csv).pack(fill="x", pady=2)
        ttk.Button(left, text="导出曲线", command=self._export_plot).pack(fill="x", pady=2)

        right = ttk.Frame(body)
        right.pack(side="left", fill="both", expand=True, padx=(14, 0))
        self.tabs = ttk.Notebook(right)
        self.tabs.pack(fill="both", expand=True)

        t1 = ttk.Frame(self.tabs)
        self.tabs.add(t1, text="历史行程")
        cols = ("slot", "start", "distance", "duration", "points")
        self.tree = ttk.Treeview(t1, columns=cols, show="headings")
        for c, t in zip(cols, ("编号", "开始时间", "距离", "时长", "点数")):
            self.tree.heading(c, text=t)
            self.tree.column(c, width=150, anchor="w")
        self.tree.pack(fill="both", expand=True)
        self.tree.bind("<<TreeviewSelect>>", self._on_select)

        t2 = ttk.Frame(self.tabs)
        self.tabs.add(t2, text="速度曲线")
        self.canvas = tk.Canvas(t2, bg="#0b1220", highlightthickness=0)
        self.canvas.pack(fill="both", expand=True)
        self.canvas.bind("<Configure>", lambda e: self._draw_plot())

        t3 = ttk.Frame(self.tabs)
        self.tabs.add(t3, text="原始日志")
        self.log = tk.Text(t3, bg="#0b1220", fg="#93a3b8", insertbackground="#e5e7eb")
        self.log.pack(fill="both", expand=True)

        self.statusbar = tk.Label(self, text="就绪", bg="#16233a", fg="#93a3b8", anchor="w")
        self.statusbar.pack(fill="x", side="bottom")

    def _ports(self) -> list[str]:
        if list_ports is None:
            return []
        return [p.device for p in list_ports.comports()]

    def _refresh_ports(self) -> None:
        self.ports["values"] = self._ports()

    def _toggle(self) -> None:
        if self.link.port is not None:
            self.link.close()
            self.btn_connect.config(text="连接")
            self.lbl_link.config(text="未连接", fg="#ef4444")
            return
        try:
            self.link.open(self.port_var.get().strip() or (self._ports() or ["COM3"])[0])
            self.btn_connect.config(text="断开")
            self.lbl_link.config(text="已连接", fg="#22c55e")
            self._cmd(bp.CMD_GET_INFO)
        except Exception as exc:
            messagebox.showerror("连接失败", str(exc))

    def _cmd(self, cmd: int, payload: bytes = b"") -> None:
        try:
            self.link.send(cmd, payload)
        except Exception as exc:
            self.statusbar.config(text=str(exc))

    def _poll(self) -> None:
        try:
            while True:
                kind, item = self.link.q.get_nowait()
                if kind == "frame":
                    self._on_frame(item)
                else:
                    self.statusbar.config(text=f"串口错误: {item}")
        except queue.Empty:
            pass
        self.lbl_time.config(text=dt.datetime.now().strftime("%H:%M:%S"))
        self.after(50, self._poll)

    def _on_frame(self, f: bp.Frame) -> None:
        base = f.cmd & 0x7F
        result = f.payload[0] if f.payload else 0
        self.log.insert("end", f"< {f.cmd:02X} seq={f.seq} len={len(f.payload)} result={result}\n")
        self.log.see("end")
        if f.cmd == bp.CMD_EVENT_REPORT:
            self._crash_banner(f.payload)
            return
        if base == bp.CMD_GET_STATUS and len(f.payload) >= 38:
            self.status = bp.parse_status(f.payload[1:])
            self._show_status()
        elif base == bp.CMD_LIST_TRIPS:
            self._fill_trips(f.payload)
        elif base == bp.CMD_READ_TRIP_CHUNK:
            self.points.extend(bp.parse_points(f.payload[1:]))
            self._draw_plot()
        elif base == bp.CMD_GET_INFO:
            self.statusbar.config(text=f"设备: {f.payload[1:9].decode(errors='ignore')}")

    def _crash_banner(self, payload: bytes) -> None:
        try:
            peak = payload[2] | (payload[3] << 8)
        except Exception:
            peak = 0
        messagebox.showwarning("冲击事件", f"设备记录了一次摔倒事件\n峰值 {peak/10:.1f} g")

    def _show_status(self) -> None:
        s = self.status
        self.speed_lbl.config(text=f"{s['speed_kmh']:.1f}")
        self.state_lbl.config(text=f"状态: {bp.STATE_TEXT[s['state']]}")
        self.gps_lbl.config(text=f"定位: {bp.GPS_TEXT[s['gps']]}  {s['lat_e7']/1e7:.6f}, "
                                 f"{s['lon_e7']/1e7:.6f}")
        self.dist_lbl.config(text=f"距离: {s['distance_m']/1000:.2f} km")
        self.time_lbl.config(text=f"时间: {s['active_s']//60:02d}:{s['active_s']%60:02d}")
        self.env_lbl.config(text=f"环境: {s['temp_c']:.1f} C  {s['humidity']} %  光照 {s['light']} %")

    def _fill_trips(self, payload: bytes) -> None:
        self.trips.clear()
        for item in self.tree.get_children():
            self.tree.delete(item)
        count = payload[1] if len(payload) > 1 else 0
        for i in range(count):
            off = 2 + i * 14
            if off + 14 > len(payload):
                break
            trip = bp.parse_trip(payload[off:off + 14])
            self.trips.append(trip)
            start = dt.datetime.utcfromtimestamp(trip["start_utc"]).strftime("%Y-%m-%d %H:%M")
            dur = f"{trip['moving_s']//60:02d}:{trip['moving_s']%60:02d}"
            self.tree.insert("", "end", values=(trip["slot"], start,
                                                f"{trip['distance_m']/1000:.2f} km", dur,
                                                trip["points"]))
        self.statusbar.config(text=f"历史行程: {count} 条")

    def _on_select(self, _evt=None) -> None:
        sel = self.tree.selection()
        if not sel:
            return
        idx = self.tree.index(sel[0])
        if idx < len(self.trips):
            self.current_trip = self.trips[idx]
            self.points.clear()
            self._cmd(bp.CMD_GET_TRIP_SUMMARY, bytes([self.current_trip["slot"]]))
            self._request_chunk(0)

    def _request_chunk(self, offset: int) -> None:
        if self.current_trip is None:
            return
        payload = bytes([self.current_trip["slot"], offset & 0xFF, (offset >> 8) & 0xFF, 3])
        self._cmd(bp.CMD_READ_TRIP_CHUNK, payload)

    def _read_all(self) -> None:
        if self.current_trip is None:
            self.statusbar.config(text="请先选择一条行程")
            return
        self.points.clear()
        total = self.current_trip["points"]
        for offset in range(0, total, 3):
            self._request_chunk(offset)
            time.sleep(0.06)  # the device answers from the main loop

    def _export_csv(self) -> None:
        if not self.points:
            messagebox.showinfo("导出", "当前没有行程点")
            return
        path = filedialog.asksaveasfilename(defaultextension=".csv",
                                            filetypes=[("CSV", "*.csv")])
        if not path:
            return
        trip = self.current_trip or {"slot": 0, "start_utc": 0, "distance_m": 0,
                                     "moving_s": 0, "points": len(self.points)}
        write_csv(path, trip, self.points)
        self.statusbar.config(text=f"已导出 {path}")

    def _export_plot(self) -> None:
        if not self.points:
            messagebox.showinfo("导出", "当前没有行程点")
            return
        path = filedialog.asksaveasfilename(defaultextension=".png",
                                            filetypes=[("PNG", "*.png")])
        if path:
            plot_points(self.points, path)
            self.statusbar.config(text=f"已导出 {path}")

    def _draw_plot(self) -> None:
        c = self.canvas
        c.delete("all")
        w = max(c.winfo_width(), 200)
        h = max(c.winfo_height(), 200)
        c.create_rectangle(60, 30, w - 20, h - 40, outline="#2d4263")
        if len(self.points) < 2:
            c.create_text(w / 2, h / 2, text="选择历史行程并读取轨迹点", fill="#93a3b8")
            return
        vmax = max(5.0, max(p["speed"] for p in self.points) * 1.1)
        for i in range(6):
            y = h - 40 - (h - 70) * i / 5
            c.create_line(60, y, w - 20, y, fill="#19263e")
            c.create_text(30, y, text=f"{vmax*i/5:.1f}", fill="#93a3b8")
        n = len(self.points)
        xy = []
        for i, p in enumerate(self.points):
            x = 60 + (w - 80) * i / (n - 1)
            y = h - 40 - (h - 70) * min(p["speed"], vmax) / vmax
            xy.extend([x, y])
        c.create_line(*xy, fill="#22d3ee", width=2)
        c.create_text(70, 12, text=f"速度 km/h  共 {n} 点", fill="#e5e7eb", anchor="w")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--demo")
    args = ap.parse_args()
    if args.selftest:
        return 1 if bp.selftest() else 0
    if args.demo:
        pts = demo_points()
        plot_points(pts, args.demo)
        with open(os.path.splitext(args.demo)[0] + ".csv", "w", newline="",
                  encoding="utf-8-sig") as f:
            w = csv.writer(f)
            w.writerow(["index", "t_offset_s", "speed_kmh"])
            for p in pts:
                w.writerow([p["index"], p["t"], p["speed"]])
        return 0
    App().mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
