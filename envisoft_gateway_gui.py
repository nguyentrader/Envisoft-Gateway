#!/usr/bin/env python3
"""
envisoft_gateway_gui.py
---------------------------------------------------------------------------
Giao dien giam sat & may chu kiem thu da luong cho Envisoft-Gateway (Nhom N08)
- Khong can cai them thu vien ngoai (dung san tkinter, http.server, socket).
- Chay song song:
    1. Modbus TCP Slave Server (0.0.0.0:5020) - FC03, chinh duoc gia tri LIVE
    2. Envisoft HTTP POST Server (0.0.0.0:8080/upload) - luu file vao uploads/
       va tra ve Date: GMT de STM32 dong bo gio Viet Nam (UTC+7)
- Co nut bat/tat HTTP Server 1-click de demo LIVE Store-and-Forward voi the SD!
---------------------------------------------------------------------------
"""

import ctypes
import math
import os
import queue
import random
import socket
import struct
import subprocess
import threading
import time
import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import tkinter as tk
from tkinter import ttk, messagebox

try:
    import serial
    import serial.tools.list_ports
    HAS_PYSERIAL = True
except ImportError:
    HAS_PYSERIAL = False

UPLOAD_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "uploads")
os.makedirs(UPLOAD_DIR, exist_ok=True)

MODBUS_TCP_PORT = 5020
HTTP_PORT = 8080
RTU_BAUDRATE = 9600
RTU_SLAVE_ID = 1

# Shared runtime state
state_lock = threading.Lock()
tcp_registers = [2300, 150, 500]
rtu_registers = [2500, 720, 1200]
server_ip_bytes = [192, 168, 137, 1]
http_accepting = True
rtu_stop_event = threading.Event()
rtu_thread = None
stats = {
    "total_files": 0,
    "queued_forwarded": 0,
    "tcp_requests": 0,
    "last_file": "---",
    "last_ts": "---",
    "last_size": 0,
    "last_payload": "",
}
ui_events = queue.Queue()


def log_event(tag: str, msg: str):
    now = datetime.datetime.now().strftime("%H:%M:%S")
    ui_events.put(("log", f"[{now}] [{tag}] {msg}"))


# =========================================================================
# 1. MODBUS TCP SLAVE SERVER (PORT 5020)
# =========================================================================
def handle_modbus_client(conn: socket.socket, addr):
    try:
        conn.settimeout(3.0)
        req = conn.recv(256)
        if len(req) < 12:
            return
        tx_id, proto_id, _length, unit_id, func_code, start_addr, qty = struct.unpack(">HHHBBHH", req[:12])
        if proto_id != 0 or func_code != 3 or qty < 1 or qty > 10:
            return

        with state_lock:
            regs = list(tcp_registers)
            stats["tcp_requests"] += 1

        out_regs = []
        for i in range(qty):
            idx = start_addr + i
            out_regs.append(regs[idx] if 0 <= idx < len(regs) else 0)

        byte_count = qty * 2
        pdu = struct.pack(">BB", func_code, byte_count) + b"".join(struct.pack(">H", v & 0xFFFF) for v in out_regs)
        mbap = struct.pack(">HHHB", tx_id, 0, len(pdu) + 1, unit_id)
        conn.sendall(mbap + pdu)
        log_event("MODBUS-TCP", f"Client {addr[0]} doc FC03 -> {out_regs}")
        ui_events.put(("refresh", None))
    except Exception:
        pass
    finally:
        try:
            conn.close()
        except Exception:
            pass


def modbus_tcp_server_thread():
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind(("0.0.0.0", MODBUS_TCP_PORT))
        srv.listen(8)
        log_event("MODBUS-TCP", f"Dang lang nghe tren cong 0.0.0.0:{MODBUS_TCP_PORT}")
    except Exception as e:
        log_event("ERROR", f"Khong mo duoc Modbus TCP :{MODBUS_TCP_PORT} ({e})")
        return

    while True:
        try:
            conn, addr = srv.accept()
            threading.Thread(target=handle_modbus_client, args=(conn, addr), daemon=True).start()
        except Exception:
            break


# =========================================================================
# 1B. MODBUS RTU SLAVE SERVER (USB-TO-RS485, 9600 8N1, SLAVE ID = 1)
# =========================================================================
def modbus_rtu_crc16(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            if crc & 0x0001:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc


def modbus_rtu_slave_loop(com_port: str):
    try:
        ser = serial.Serial(com_port, RTU_BAUDRATE, timeout=0.05)
        log_event("MODBUS-RTU", f"Da mo USB-RS485 {com_port} @ {RTU_BAUDRATE} 8N1 (Slave ID={RTU_SLAVE_ID})")
    except Exception as e:
        log_event("ERROR", f"Khong mo duoc cong RTU {com_port}: {e}")
        return

    buf = bytearray()
    last_rx = time.monotonic()
    try:
        while not rtu_stop_event.is_set():
            chunk = ser.read(64)
            now = time.monotonic()
            if chunk:
                if (now - last_rx) > 0.05:
                    buf.clear()
                buf.extend(chunk)
                last_rx = now

            if len(buf) >= 8:
                # Tim frame 8 byte FC03 hop le
                matched = False
                for i in range(len(buf) - 7):
                    frame = bytes(buf[i:i + 8])
                    if frame[0] == RTU_SLAVE_ID and frame[1] == 3:
                        calc = modbus_rtu_crc16(frame[:6])
                        recv = frame[6] | (frame[7] << 8)
                        if calc == recv:
                            start_addr, qty = struct.unpack(">HH", frame[2:6])
                            if 1 <= qty <= 10:
                                with state_lock:
                                    regs = list(rtu_registers)
                                    ipb = list(server_ip_bytes)
                                # Reg 0..2: RTU sensors | Reg 3..4: Server IPv4 gui tu dong sang STM32
                                ip_reg3 = ((ipb[0] & 0xFF) << 8) | (ipb[1] & 0xFF)
                                ip_reg4 = ((ipb[2] & 0xFF) << 8) | (ipb[3] & 0xFF)
                                full_regs = regs + [ip_reg3, ip_reg4]
                                out_regs = [full_regs[start_addr + k] if 0 <= (start_addr + k) < len(full_regs) else 0 for k in range(qty)]
                                pdu = struct.pack(">BBB", RTU_SLAVE_ID, 3, qty * 2) + b"".join(struct.pack(">H", v & 0xFFFF) for v in out_regs)
                                c = modbus_rtu_crc16(pdu)
                                resp = pdu + struct.pack("<H", c)
                                ser.write(resp)
                                ser.flush()
                                log_event("MODBUS-RTU", f"STM32 doc FC03 qua {com_port} -> RTU={out_regs[:3]} (IP={ipb[0]}.{ipb[1]}.{ipb[2]}.{ipb[3]})")
                                ui_events.put(("refresh", None))
                            del buf[:i + 8]
                            matched = True
                            break
                if not matched and len(buf) > 32:
                    buf.clear()
    except Exception as e:
        log_event("ERROR", f"Loi luong Modbus RTU ({com_port}): {e}")
    finally:
        try:
            ser.close()
        except Exception:
            pass
        log_event("MODBUS-RTU", f"Da dong cong USB-RS485 {com_port}")


# =========================================================================
# 2. ENVISOFT HTTP POST SERVER (PORT 8080)
# =========================================================================
class EnvisoftHTTPHandler(BaseHTTPRequestHandler):
    def log_message(self, format, *args):
        return  # suppress default stderr noise

    def do_POST(self):
        with state_lock:
            online = http_accepting

        if not online:
            # Gia lap mat mang / server ngung nhan -> Gateway se STORE vao the SD
            self.send_response(503)
            self.send_header("Content-Type", "text/plain")
            self.end_headers()
            self.wfile.write(b"Server offline (simulated)")
            log_event("HTTP-OFFLINE", f"Tu choi POST {self.path} (503) -> Gateway se luu vao the SD!")
            return

        content_len = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(content_len) if content_len > 0 else b""
        x_filename = self.headers.get("X-Filename", "")

        now_str = datetime.datetime.now().strftime("%Y%m%d_%H%M%S_%f")
        is_forwarded = "QUEUE" in x_filename.upper()
        prefix = "forwarded" if is_forwarded else "gateway"
        saved_name = f"{prefix}_{now_str}.txt"
        saved_path = os.path.join(UPLOAD_DIR, saved_name)

        with open(saved_path, "wb") as f:
            f.write(body)

        text_body = body.decode("utf-8", errors="replace")
        lines = [ln.strip() for ln in text_body.splitlines() if ln.strip()]
        ts_line = lines[1] if len(lines) >= 2 else datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")

        with state_lock:
            stats["total_files"] += 1
            if is_forwarded:
                stats["queued_forwarded"] += 1
            stats["last_file"] = saved_name
            stats["last_ts"] = ts_line
            stats["last_size"] = len(body)
            stats["last_payload"] = text_body

        resp_body = b"HTTP upload OK"
        self.send_response(200)
        self.send_header("Content-type", "text/plain")
        self.send_header("Content-Length", str(len(resp_body)))
        self.end_headers()
        self.wfile.write(resp_body)

        tag = "SD-FORWARD" if is_forwarded else "HTTP-POST"
        log_event(tag, f"Nhan {saved_name} ({len(body)} B) | X-Filename={x_filename or 'N/A'} | TS={ts_line}")
        ui_events.put(("refresh", None))


def http_server_thread():
    try:
        httpd = ThreadingHTTPServer(("0.0.0.0", HTTP_PORT), EnvisoftHTTPHandler)
        log_event("HTTP-SERVER", f"Dang lang nghe POST http://0.0.0.0:{HTTP_PORT}/upload")
        httpd.serve_forever()
    except Exception as e:
        log_event("ERROR", f"Khong mo duoc HTTP Server :{HTTP_PORT} ({e})")


# =========================================================================
# 3. GIAO DIEN TKINTER (PHONG CACH CE-UIT EMERALD GREEN)
# =========================================================================
class EnvisoftMonitorApp:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("Envisoft Gateway Monitor -- Nhom N08 (UIT - CE)")
        self.root.geometry("1040x680")
        self.root.configure(bg="#F4FBF8")

        # Header
        hdr = tk.Frame(root, bg="#006B4E", height=64)
        hdr.pack(fill=tk.X)
        hdr.pack_propagate(False)

        tk.Label(
            hdr,
            text="ENVISOFT GATEWAY MONITOR  |  NHOM N08 (STM32 + W5500 + microSD)",
            bg="#006B4E", fg="white", font=("Arial", 14, "bold")
        ).pack(side=tk.LEFT, padx=16, pady=14)

        self.status_badge = tk.Label(
            hdr, text="  SERVER: ONLINE (200 OK)  ",
            bg="#00B050", fg="white", font=("Arial", 10, "bold"), padx=10, pady=4
        )
        self.status_badge.pack(side=tk.RIGHT, padx=16)

        # Control & KPI Row
        top_row = tk.Frame(root, bg="#F4FBF8")
        top_row.pack(fill=tk.X, padx=14, pady=10)

        self.kpi_total = self._make_kpi(top_row, "Tong tep Envisoft da nhan", "0", "#006B4E")
        self.kpi_fwd   = self._make_kpi(top_row, "Tep day bu tu the SD (Forward)", "0", "#009E5A")
        self.kpi_ts    = self._make_kpi(top_row, "Nhan thoi gian moi nhat (UTC+7)", "---", "#1E4E79")

        # Offline Simulation Button
        btn_frame = tk.Frame(top_row, bg="#F4FBF8")
        btn_frame.pack(side=tk.RIGHT, padx=4)
        self.toggle_btn = tk.Button(
            btn_frame,
            text="NGAT SERVER\n(Gia lap mat mang)",
            bg="#C0392B", fg="white", activebackground="#96281B", activeforeground="white",
            font=("Arial", 10, "bold"), width=20, height=3, relief=tk.FLAT, cursor="hand2",
            command=self.toggle_server
        )
        self.toggle_btn.pack()

        # Middle split: Left (Modbus TCP controls + Sensor table), Right (Latest Envisoft file)
        mid = tk.Frame(root, bg="#F4FBF8")
        mid.pack(fill=tk.BOTH, expand=False, padx=14, pady=4)

        left_box = tk.LabelFrame(
            mid, text=" Gia tri Thanh ghi & Cam bien (Modbus TCP :5020 & Modbus RTU RS485) ",
            bg="white", fg="#006B4E", font=("Arial", 10, "bold"), padx=10, pady=8
        )
        left_box.pack(side=tk.LEFT, fill=tk.BOTH, expand=True, padx=(0, 8))

        # Live Modbus TCP Register Editor
        edit_row = tk.Frame(left_box, bg="white")
        edit_row.pack(fill=tk.X, pady=(0, 6))
        self.reg_vars = [tk.StringVar(value=str(v)) for v in tcp_registers]
        for idx, lbl in enumerate(["TCP_REG0:", "TCP_REG1:", "TCP_REG2:"]):
            tk.Label(edit_row, text=lbl, bg="white", font=("Arial", 9, "bold")).pack(side=tk.LEFT, padx=(0, 3))
            tk.Entry(edit_row, textvariable=self.reg_vars[idx], width=7, font=("Consolas", 10)).pack(side=tk.LEFT, padx=(0, 8))
        tk.Button(
            edit_row, text="Cap nhat TCP", bg="#006B4E", fg="white",
            font=("Arial", 9, "bold"), relief=tk.FLAT, padx=10, cursor="hand2",
            command=self.apply_tcp_regs
        ).pack(side=tk.LEFT)

        # Live Modbus RTU Register Editor + COM Port selector
        rtu_row = tk.Frame(left_box, bg="white")
        rtu_row.pack(fill=tk.X, pady=(0, 8))
        self.rtu_vars = [tk.StringVar(value=str(v)) for v in rtu_registers]
        for idx, lbl in enumerate(["RTU_REG0:", "RTU_REG1:", "RTU_REG2:"]):
            tk.Label(rtu_row, text=lbl, bg="white", font=("Arial", 9, "bold")).pack(side=tk.LEFT, padx=(0, 3))
            tk.Entry(rtu_row, textvariable=self.rtu_vars[idx], width=7, font=("Consolas", 10)).pack(side=tk.LEFT, padx=(0, 8))
        tk.Button(
            rtu_row, text="Cap nhat RTU", bg="#1E4E79", fg="white",
            font=("Arial", 9, "bold"), relief=tk.FLAT, padx=10, cursor="hand2",
            command=self.apply_rtu_regs
        ).pack(side=tk.LEFT)

        com_row = tk.Frame(left_box, bg="white")
        com_row.pack(fill=tk.X, pady=(0, 8))
        tk.Label(com_row, text="USB-RS485 COM:", bg="white", font=("Arial", 9, "bold")).pack(side=tk.LEFT, padx=(0, 4))
        self.rtu_com_var = tk.StringVar(value="")
        self.rtu_com_combo = ttk.Combobox(com_row, textvariable=self.rtu_com_var, width=12, state="readonly")
        self.rtu_com_combo.pack(side=tk.LEFT, padx=(0, 6))
        tk.Button(com_row, text="Quet COM", bg="#64748B", fg="white", font=("Arial", 8, "bold"),
                  relief=tk.FLAT, padx=8, cursor="hand2", command=self.refresh_com_ports).pack(side=tk.LEFT, padx=(0, 6))
        self.rtu_btn = tk.Button(com_row, text="Bat RTU Slave", bg="#009E5A", fg="white", font=("Arial", 8, "bold"),
                                 relief=tk.FLAT, padx=10, cursor="hand2", command=self.toggle_rtu_slave)
        self.rtu_btn.pack(side=tk.LEFT, padx=(0, 8))

        self.auto_sim_running = False
        self.sim_step = 0
        self.sim_btn = tk.Button(com_row, text="Bat Auto Sim (TCP+RTU)", bg="#7C3AED", fg="white",
                                 font=("Arial", 8, "bold"), relief=tk.FLAT, padx=10, cursor="hand2",
                                 command=self.toggle_auto_sim)
        self.sim_btn.pack(side=tk.LEFT, padx=(0, 6))
        tk.Button(com_row, text="Random", bg="#D97706", fg="white", font=("Arial", 8, "bold"),
                  relief=tk.FLAT, padx=8, cursor="hand2", command=self.randomize_once).pack(side=tk.LEFT)
        self.refresh_com_ports()

        # Dynamic Server IP row (nhap IP tra tu ipconfig -> gui sang STM32 qua RTU, khong can quyen Admin!)
        ip_row = tk.Frame(left_box, bg="white")
        ip_row.pack(fill=tk.X, pady=(0, 8))
        tk.Label(ip_row, text="IP Laptop (ipconfig):", bg="white", font=("Arial", 9, "bold")).pack(side=tk.LEFT, padx=(0, 4))
        self.ip_var = tk.StringVar(value="192.168.137.1")
        self.ip_combo = ttk.Combobox(ip_row, textvariable=self.ip_var, width=16)
        self.ip_combo.pack(side=tk.LEFT, padx=(0, 6))
        tk.Button(ip_row, text="Quet IP", bg="#64748B", fg="white", font=("Arial", 8, "bold"),
                  relief=tk.FLAT, padx=8, cursor="hand2", command=self.refresh_local_ips).pack(side=tk.LEFT, padx=(0, 6))
        tk.Button(ip_row, text="Gui IP -> STM32", bg="#0284C7", fg="white", font=("Arial", 8, "bold"),
                  relief=tk.FLAT, padx=10, cursor="hand2", command=self.apply_server_ip).pack(side=tk.LEFT)
        self.refresh_local_ips()

        cols = ("param", "value", "status")
        self.tree = ttk.Treeview(left_box, columns=cols, show="headings", height=6)
        self.tree.heading("param", text="Ma thong so")
        self.tree.heading("value", text="Gia tri do")
        self.tree.heading("status", text="Ma trang thai")
        self.tree.column("param", width=150, anchor=tk.W)
        self.tree.column("value", width=120, anchor=tk.CENTER)
        self.tree.column("status", width=150, anchor=tk.CENTER)
        self.tree.pack(fill=tk.BOTH, expand=True)

        right_box = tk.LabelFrame(
            mid, text=" Noi dung tep Envisoft moi nhat (uploads/) ",
            bg="white", fg="#006B4E", font=("Arial", 10, "bold"), padx=10, pady=8
        )
        right_box.pack(side=tk.RIGHT, fill=tk.BOTH, expand=True)

        self.file_meta_lbl = tk.Label(
            right_box, text="Tep: ---  |  Kich thuoc: 0 bytes",
            bg="white", fg="#4A5568", font=("Arial", 9, "italic"), anchor=tk.W
        )
        self.file_meta_lbl.pack(fill=tk.X, pady=(0, 4))

        self.payload_text = tk.Text(
            right_box, height=9, width=42, bg="#F8FAFC", fg="#1A202C",
            font=("Consolas", 10), relief=tk.SOLID, bd=1
        )
        self.payload_text.pack(fill=tk.BOTH, expand=True)

        # Bottom: Live Event Log
        log_box = tk.LabelFrame(
            root, text=" Nhat ky van hanh thoi gian thuc (Modbus TCP :5020 | Modbus RTU | HTTP POST :8080 | SD Forward) ",
            bg="white", fg="#006B4E", font=("Arial", 10, "bold"), padx=10, pady=6
        )
        log_box.pack(fill=tk.BOTH, expand=True, padx=14, pady=(6, 12))

        self.log_text = tk.Text(
            log_box, height=10, bg="#111827", fg="#D1FAE5",
            font=("Consolas", 10), relief=tk.FLAT
        )
        self.log_text.pack(fill=tk.BOTH, expand=True)

        self.root.after(150, self.poll_events)

    def _make_kpi(self, parent, title, val, color):
        card = tk.Frame(parent, bg="white", highlightbackground="#9CD8BC", highlightthickness=1, padx=14, pady=8)
        card.pack(side=tk.LEFT, fill=tk.X, expand=True, padx=(0, 10))
        tk.Label(card, text=title, bg="white", fg="#4A5568", font=("Arial", 9)).pack(anchor=tk.W)
        v_lbl = tk.Label(card, text=val, bg="white", fg=color, font=("Arial", 18, "bold"))
        v_lbl.pack(anchor=tk.W)
        return v_lbl

    def toggle_server(self):
        global http_accepting
        with state_lock:
            http_accepting = not http_accepting
            online = http_accepting
        if online:
            self.status_badge.config(text="  SERVER: ONLINE (200 OK)  ", bg="#00B050")
            self.toggle_btn.config(text="NGAT SERVER\n(Gia lap mat mang)", bg="#C0392B")
            log_event("CONTROL", "DA BAT LAI HTTP SERVER -> Cho STM32 tu dong day bu tu the SD!")
        else:
            self.status_badge.config(text="  SERVER: OFFLINE (503)  ", bg="#C0392B")
            self.toggle_btn.config(text="BAT LAI SERVER\n(Nhan day bu SD)", bg="#009E5A")
            log_event("CONTROL", "DA NGAT HTTP SERVER -> STM32 se chuyen sang STORE vao the SD!")

    def apply_tcp_regs(self):
        try:
            vals = [max(0, min(65535, int(v.get().strip()))) for v in self.reg_vars]
        except ValueError:
            messagebox.showerror("Loi gia tri", "Vui long nhap so nguyen 0..65535 cho thanh ghi Modbus TCP.")
            return
        with state_lock:
            tcp_registers[:] = vals
        log_event("CONTROL", f"Da cap nhat thanh ghi Modbus TCP thanh {vals}")

    def apply_rtu_regs(self):
        try:
            vals = [max(0, min(65535, int(v.get().strip()))) for v in self.rtu_vars]
        except ValueError:
            messagebox.showerror("Loi gia tri", "Vui long nhap so nguyen 0..65535 cho thanh ghi Modbus RTU.")
            return
        with state_lock:
            rtu_registers[:] = vals
        log_event("CONTROL", f"Da cap nhat thanh ghi Modbus RTU thanh {vals}")

    def refresh_com_ports(self):
        if not HAS_PYSERIAL:
            self.rtu_com_combo["values"] = []
            return
        ports = [p.device for p in serial.tools.list_ports.comports()]
        self.rtu_com_combo["values"] = ports
        if ports and self.rtu_com_var.get() not in ports:
            self.rtu_com_var.set(ports[0])

    def toggle_rtu_slave(self):
        global rtu_thread
        if not HAS_PYSERIAL:
            messagebox.showwarning("Thieu pyserial", "Vui long cai pyserial de chay Modbus RTU:\n  pip install pyserial")
            return
        if rtu_thread is not None and rtu_thread.is_alive():
            rtu_stop_event.set()
            rtu_thread.join(timeout=1.0)
            rtu_thread = None
            self.rtu_btn.config(text="Bat RTU Slave", bg="#009E5A")
            return
        com = self.rtu_com_var.get().strip()
        if not com:
            self.refresh_com_ports()
            com = self.rtu_com_var.get().strip()
        if not com:
            messagebox.showwarning("Chua thay cong COM", "Khong tim thay cong USB-RS485 nao. Hay cam USB-RS485 roi bam Quet COM.")
            return
        rtu_stop_event.clear()
        rtu_thread = threading.Thread(target=modbus_rtu_slave_loop, args=(com,), daemon=True)
        rtu_thread.start()
        self.rtu_btn.config(text="Tat RTU Slave", bg="#C0392B")

    def _set_simulated_values(self, new_tcp, new_rtu):
        with state_lock:
            tcp_registers[:] = new_tcp
            rtu_registers[:] = new_rtu
        for i, val in enumerate(new_tcp):
            self.reg_vars[i].set(str(val))
        for i, val in enumerate(new_rtu):
            self.rtu_vars[i].set(str(val))

    def randomize_once(self):
        new_tcp = [random.randint(2100, 2600), random.randint(100, 350), random.randint(400, 850)]
        new_rtu = [random.randint(2400, 3200), random.randint(650, 850), random.randint(900, 1500)]
        self._set_simulated_values(new_tcp, new_rtu)
        log_event("SIMULATOR", f"Phat ngau nhien -> TCP={new_tcp} | RTU={new_rtu}")

    def toggle_auto_sim(self):
        self.auto_sim_running = not self.auto_sim_running
        if self.auto_sim_running:
            self.sim_btn.config(text="Tat Auto Sim", bg="#C0392B")
            log_event("SIMULATOR", "DA BAT phat du lieu gia lap LIVE cho ca Modbus TCP & RTU (cap nhat moi 2s)")
            self._tick_auto_sim()
        else:
            self.sim_btn.config(text="Bat Auto Sim (TCP+RTU)", bg="#7C3AED")
            log_event("SIMULATOR", "Da tat phat du lieu gia lap tu dong")

    def _tick_auto_sim(self):
        if not self.auto_sim_running:
            return
        self.sim_step += 1
        phase = self.sim_step * 0.35
        new_tcp = [
            int(2300 + 180 * math.sin(phase) + random.randint(-15, 15)),
            int(180 + 45 * math.cos(phase * 0.8) + random.randint(-5, 5)),
            int(520 + 90 * math.sin(phase * 0.5) + random.randint(-10, 10)),
        ]
        new_rtu = [
            int(2750 + 220 * math.cos(phase * 0.7) + random.randint(-20, 20)),
            int(720 + 60 * math.sin(phase * 1.1) + random.randint(-8, 8)),
            int(1200 + 150 * math.cos(phase * 0.4) + random.randint(-15, 15)),
        ]
        self._set_simulated_values(new_tcp, new_rtu)
        self.root.after(2000, self._tick_auto_sim)

    def refresh_local_ips(self):
        ips = get_local_ipv4s()
        self.ip_combo["values"] = ips
        # Uu tien chon 192.168.137.1, sau do toi 169.254.x.x (cap LAN truc tiep)
        chosen = None
        if "192.168.137.1" in ips:
            chosen = "192.168.137.1"
        else:
            for ip in ips:
                if ip.startswith("169.254."):
                    chosen = ip
                    break
        if not chosen and ips:
            chosen = ips[0]
        if chosen:
            self.ip_var.set(chosen)
            parts = [int(x) for x in chosen.split(".")]
            with state_lock:
                server_ip_bytes[:] = parts

    def apply_server_ip(self):
        raw = self.ip_var.get().strip()
        parts = raw.split(".")
        if len(parts) != 4:
            messagebox.showerror("IP khong hop le", "Vui long nhap dung dinh dang IPv4 (vi du: 169.254.12.34)")
            return
        try:
            nums = [int(p) for p in parts]
            if any(n < 0 or n > 255 for n in nums) or nums[0] == 0:
                raise ValueError
        except ValueError:
            messagebox.showerror("IP khong hop le", "Moi octet phai la so tu 0..255.")
            return
        with state_lock:
            server_ip_bytes[:] = nums
        log_event("CONTROL", f"Da dat IP Server = {raw} -> STM32 se tu dong cap nhat W5500 qua RTU o chu ky tiep theo!")

    def refresh_ui(self):
        with state_lock:
            st = dict(stats)
        self.kpi_total.config(text=str(st["total_files"]))
        self.kpi_fwd.config(text=str(st["queued_forwarded"]))
        self.kpi_ts.config(text=st["last_ts"])
        self.file_meta_lbl.config(text=f"Tep: {st['last_file']}  |  Kich thuoc: {st['last_size']} bytes")

        self.payload_text.delete("1.0", tk.END)
        self.payload_text.insert(tk.END, st["last_payload"])

        # Parse table lines
        for row in self.tree.get_children():
            self.tree.delete(row)
        lines = [ln.strip() for ln in st["last_payload"].splitlines() if ln.strip()]
        for ln in lines[2:]:
            parts = ln.split("\t")
            if len(parts) >= 3:
                st_txt = "00 (Binh thuong)" if parts[2] == "00" else f"{parts[2]} (Loi/Canh bao)"
                self.tree.insert("", tk.END, values=(parts[0], parts[1], st_txt))

    def poll_events(self):
        try:
            while True:
                kind, payload = ui_events.get_nowait()
                if kind == "log":
                    self.log_text.insert(tk.END, payload + "\n")
                    self.log_text.see(tk.END)
                elif kind == "refresh":
                    self.refresh_ui()
        except queue.Empty:
            pass
        self.root.after(150, self.poll_events)


def get_local_ipv4s():
    ips = set()
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            ips.add(info[4][0])
    except Exception:
        pass
    return sorted(ips)


def main():
    threading.Thread(target=modbus_tcp_server_thread, daemon=True).start()
    threading.Thread(target=http_server_thread, daemon=True).start()

    root = tk.Tk()
    EnvisoftMonitorApp(root)
    ips = get_local_ipv4s()
    log_event("SYSTEM", f"Thu muc luu tep Envisoft: {UPLOAD_DIR}")
    log_event("SYSTEM", f"IPv4 hien co tren PC: {', '.join(ips) if ips else 'khong ro'}")
    if "192.168.137.1" in ips:
        log_event("SYSTEM", "OK: Da phat hien IP Windows ICS 192.168.137.1 -> San sang nhan STM32 (192.168.137.2)!")
    else:
        log_event("WARN", "Chua thay IP 192.168.137.1 tren PC! Hay bat Windows ICS hoac dat IP tinh Ethernet = 192.168.137.1")
    root.mainloop()


if __name__ == "__main__":
    main()
