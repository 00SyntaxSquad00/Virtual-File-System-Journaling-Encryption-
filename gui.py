import os
import queue
import subprocess
import threading
import tkinter as tk
from tkinter import messagebox, scrolledtext, ttk


class VFSGuiApp:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("Custom VFS Studio — Journaling & Encryption")
        self.root.geometry("1040x720")
        self.root.minsize(920, 650)

        self.bg_main = "#0f172a"
        self.bg_card = "#1e293b"
        self.bg_input = "#0b1120"
        self.bg_log = "#060a13"
        self.fg_text = "#f8fafc"
        self.fg_muted = "#94a3b8"
        self.accent_cyan = "#0ea5e9"
        self.accent_green = "#10b981"
        self.accent_amber = "#f59e0b"
        self.accent_red = "#ef4444"
        self.accent_purple = "#8b5cf6"
        self.border_color = "#334155"

        self.root.configure(bg=self.bg_main)

        self.exe_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "vfs_app.exe")
        self.proc = None
        self.log_queue = queue.Queue()
        self.stop_reader = False

        self._setup_styles()
        self._build_ui()
        self._start_process()
        self._poll_log_queue()

    def _setup_styles(self):
        style = ttk.Style()
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass

        style.configure("Main.TFrame", background=self.bg_main)
        style.configure(
            "Title.TLabel",
            background=self.bg_main,
            foreground=self.fg_text,
            font=("Segoe UI", 16, "bold"),
        )
        style.configure(
            "Subtitle.TLabel",
            background=self.bg_main,
            foreground=self.fg_muted,
            font=("Segoe UI", 10),
        )
        style.configure(
            "Section.TLabel",
            background=self.bg_card,
            foreground="#38bdf8",
            font=("Segoe UI", 11, "bold"),
        )
        style.configure(
            "Field.TLabel",
            background=self.bg_card,
            foreground=self.fg_text,
            font=("Segoe UI", 10, "bold"),
        )
        style.configure(
            "Enc.TCheckbutton",
            background=self.bg_card,
            foreground="#fbbf24",
            font=("Segoe UI", 10, "bold"),
        )
        style.map("Enc.TCheckbutton", background=[("active", self.bg_card)])

        base_btn = {
            "font": ("Segoe UI", 10, "bold"),
            "padding": (11, 7),
            "borderwidth": 0,
        }

        style.configure("Primary.TButton", background=self.accent_cyan, foreground="#ffffff", **base_btn)
        style.map("Primary.TButton", background=[("active", "#0284c7")])

        style.configure("Success.TButton", background=self.accent_green, foreground="#ffffff", **base_btn)
        style.map("Success.TButton", background=[("active", "#059669")])

        style.configure("Purple.TButton", background=self.accent_purple, foreground="#ffffff", **base_btn)
        style.map("Purple.TButton", background=[("active", "#7c3aed")])

        style.configure("Warning.TButton", background=self.accent_amber, foreground="#0f172a", **base_btn)
        style.map("Warning.TButton", background=[("active", "#d97706")])

        style.configure("Danger.TButton", background=self.accent_red, foreground="#ffffff", **base_btn)
        style.map("Danger.TButton", background=[("active", "#dc2626")])

        style.configure("Neutral.TButton", background="#334155", foreground=self.fg_text, **base_btn)
        style.map("Neutral.TButton", background=[("active", "#475569")])

    def _make_entry(self, parent, width=20, default_text=""):
        ent = tk.Entry(
            parent,
            width=width,
            bg=self.bg_input,
            fg=self.fg_text,
            insertbackground="#38bdf8",
            relief=tk.FLAT,
            highlightthickness=1,
            highlightbackground=self.border_color,
            highlightcolor=self.accent_cyan,
            font=("Consolas", 11),
        )
        if default_text:
            ent.insert(0, default_text)
        return ent

    def _build_ui(self):
        container = ttk.Frame(self.root, style="Main.TFrame", padding=14)
        container.pack(fill=tk.BOTH, expand=True)

        header_frame = ttk.Frame(container, style="Main.TFrame")
        header_frame.pack(fill=tk.X, pady=(0, 10))

        ttk.Label(header_frame, text="Custom VFS Control Panel", style="Title.TLabel").pack(anchor=tk.W)
        ttk.Label(
            header_frame,
            text="16 MB Virtual Disk  •  Atomic Journaling & Crash Recovery  •  XOR Encryption & Octal Permissions",
            style="Subtitle.TLabel",
        ).pack(anchor=tk.W, pady=(2, 0))

        disk_card = tk.Frame(
            container,
            bg=self.bg_card,
            highlightthickness=1,
            highlightbackground=self.border_color,
            padx=12,
            pady=10,
        )
        disk_card.pack(fill=tk.X, pady=(0, 10))

        ttk.Label(disk_card, text="DISK & SYSTEM CONTROLS", style="Section.TLabel").pack(anchor=tk.W, pady=(0, 8))

        disk_btns = tk.Frame(disk_card, bg=self.bg_card)
        disk_btns.pack(fill=tk.X)

        ttk.Button(disk_btns, text="Format Disk", style="Primary.TButton", command=lambda: self._send_cmd("format")).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(disk_btns, text="Mount Disk", style="Success.TButton", command=lambda: self._send_cmd("mount")).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(disk_btns, text="List Files (ls)", style="Neutral.TButton", command=lambda: self._send_cmd("ls")).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(disk_btns, text="Disk Usage (df)", style="Neutral.TButton", command=lambda: self._send_cmd("df")).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(disk_btns, text="Clear Log", style="Neutral.TButton", command=self._clear_log).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(disk_btns, text="Restart CLI", style="Warning.TButton", command=self._restart_process).pack(side=tk.RIGHT)

        ops_card = tk.Frame(
            container,
            bg=self.bg_card,
            highlightthickness=1,
            highlightbackground=self.border_color,
            padx=12,
            pady=10,
        )
        ops_card.pack(fill=tk.X, pady=(0, 10))

        ttk.Label(ops_card, text="FILE & SECURITY OPERATIONS", style="Section.TLabel").grid(row=0, column=0, columnspan=8, sticky=tk.W, pady=(0, 8))

        ttk.Label(ops_card, text="File Name:", style="Field.TLabel").grid(row=1, column=0, sticky=tk.W, padx=(0, 6), pady=5)
        self.name_entry = self._make_entry(ops_card, width=20)
        self.name_entry.grid(row=1, column=1, padx=(0, 10), pady=5)

        self.enc_var = tk.BooleanVar(value=False)
        ttk.Checkbutton(ops_card, text="Encrypt (enc)", variable=self.enc_var, style="Enc.TCheckbutton").grid(row=1, column=2, padx=(0, 10), pady=5)

        ttk.Label(ops_card, text="Key:", style="Field.TLabel").grid(row=1, column=3, sticky=tk.W, padx=(0, 6), pady=5)
        self.key_entry = self._make_entry(ops_card, width=15, default_text="secret")
        self.key_entry.grid(row=1, column=4, padx=(0, 10), pady=5)

        ttk.Label(ops_card, text="Perm (octal):", style="Field.TLabel").grid(row=1, column=5, sticky=tk.W, padx=(0, 6), pady=5)
        self.perm_entry = self._make_entry(ops_card, width=9, default_text="0644")
        self.perm_entry.grid(row=1, column=6, pady=5)

        ttk.Label(ops_card, text="Content:", style="Field.TLabel").grid(row=2, column=0, sticky=tk.W, padx=(0, 6), pady=6)
        self.text_entry = self._make_entry(ops_card, width=66)
        self.text_entry.grid(row=2, column=1, columnspan=6, sticky=tk.W + tk.E, pady=6)

        action_row = tk.Frame(ops_card, bg=self.bg_card)
        action_row.grid(row=3, column=0, columnspan=8, sticky=tk.W, pady=(8, 2))

        ttk.Button(action_row, text="Touch", style="Primary.TButton", command=self._do_touch).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(action_row, text="Write", style="Success.TButton", command=self._do_write).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(action_row, text="Read", style="Purple.TButton", command=self._do_read).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(action_row, text="Stat", style="Neutral.TButton", command=self._do_stat).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(action_row, text="Chmod", style="Warning.TButton", command=self._do_chmod).pack(side=tk.LEFT, padx=(0, 8))
        ttk.Button(action_row, text="Remove (rm)", style="Danger.TButton", command=self._do_rm).pack(side=tk.LEFT, padx=(0, 16))
        ttk.Button(action_row, text="Simulate Crash", style="Danger.TButton", command=self._do_crash).pack(side=tk.LEFT)

        log_card = tk.Frame(
            container,
            bg=self.bg_card,
            highlightthickness=1,
            highlightbackground=self.border_color,
            padx=12,
            pady=10,
        )
        log_card.pack(fill=tk.BOTH, expand=True)

        ttk.Label(log_card, text="OUTPUT & JOURNAL RECOVERY LOG", style="Section.TLabel").pack(anchor=tk.W, pady=(0, 8))

        self.output_area = scrolledtext.ScrolledText(
            log_card,
            wrap=tk.WORD,
            bg=self.bg_log,
            fg="#e2e8f0",
            insertbackground="#38bdf8",
            relief=tk.FLAT,
            highlightthickness=1,
            highlightbackground=self.border_color,
            font=("Consolas", 11),
            padx=10,
            pady=8,
        )
        self.output_area.pack(fill=tk.BOTH, expand=True)

        self.output_area.tag_config("cmd", foreground="#38bdf8", font=("Consolas", 11, "bold"))
        self.output_area.tag_config("ok", foreground="#34d399")
        self.output_area.tag_config("warn", foreground="#fbbf24")
        self.output_area.tag_config("err", foreground="#f87171")
        self.output_area.tag_config("info", foreground="#c084fc")

    def _clear_log(self):
        self.output_area.delete("1.0", tk.END)

    def _start_process(self):
        if not os.path.exists(self.exe_path):
            messagebox.showerror("Missing Executable", f"Could not find:\n{self.exe_path}\nCompile vfs_app.exe first.")
            return

        self.stop_reader = False
        self.proc = subprocess.Popen(
            [self.exe_path],
            cwd=os.path.dirname(self.exe_path),
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        self.log_queue.put(("[GUI] Started vfs_app.exe session.\n", "info"))

        t = threading.Thread(target=self._stream_reader, args=(self.proc,), daemon=True)
        t.start()

    def _stream_reader(self, proc):
        try:
            while not self.stop_reader and proc.stdout is not None:
                ch = proc.stdout.read(1)
                if not ch:
                    break
                buf = [ch]
                while not ch.endswith("\n"):
                    nxt = proc.stdout.read(1)
                    if not nxt:
                        break
                    buf.append(nxt)
                    ch = nxt
                    if "".join(buf).endswith("vfs> "):
                        break
                line = "".join(buf)
                if line.strip() == "vfs>":
                    continue
                self.log_queue.put((line, ""))
        except Exception:
            pass

        code = proc.poll()
        if code is not None and not self.stop_reader:
            self.log_queue.put((f"[GUI] vfs_app.exe exited (code {code}). Click 'Mount Disk' to recover.\n", "warn"))

    def _poll_log_queue(self):
        try:
            while True:
                msg, tag = self.log_queue.get_nowait()
                self._append_log(msg, tag)
        except queue.Empty:
            pass
        self.root.after(60, self._poll_log_queue)

    def _restart_process(self):
        self.stop_reader = True
        if self.proc and self.proc.poll() is None:
            try:
                self.proc.stdin.write("exit\n")
                self.proc.stdin.flush()
                self.proc.terminate()
            except Exception:
                pass
        self._start_process()

    def _append_log(self, msg: str, tag: str = ""):
        if tag:
            self.output_area.insert(tk.END, msg, tag)
        else:
            for line in msg.splitlines(keepends=True):
                lower = line.lower()
                if "[ok]" in lower or "wrote " in lower:
                    self.output_area.insert(tk.END, line, "ok")
                elif "[journal recovery]" in lower or "replayed" in lower:
                    self.output_area.insert(tk.END, line, "info")
                elif "crash simulated" in lower or "warning" in lower:
                    self.output_area.insert(tk.END, line, "warn")
                elif "[error]" in lower or "denied" in lower:
                    self.output_area.insert(tk.END, line, "err")
                else:
                    self.output_area.insert(tk.END, line)
        self.output_area.see(tk.END)

    def _send_cmd(self, cmd: str):
        if not self.proc or self.proc.poll() is not None:
            self._append_log("[Info] Process was stopped/crashed. Starting a fresh session...\n", "warn")
            self._start_process()
            if not self.proc or self.proc.poll() is not None:
                return

        self._append_log(f"\nvfs> {cmd}\n", "cmd")
        try:
            self.proc.stdin.write(cmd + "\n")
            self.proc.stdin.flush()
        except Exception as e:
            self._append_log(f"[GUI Error] {e}\n", "err")

    def _get_name(self) -> str:
        name = self.name_entry.get().strip()
        if not name:
            messagebox.showwarning("Input Required", "Please enter a file or directory name.")
        return name

    def _do_touch(self):
        name = self._get_name()
        if name:
            cmd = f"touch {name} enc" if self.enc_var.get() else f"touch {name}"
            self._send_cmd(cmd)

    def _do_write(self):
        name = self._get_name()
        if not name:
            return
        text = self.text_entry.get().strip()
        key = self.key_entry.get().strip()
        cmd = f"write {name} {text} {key}" if key else f"write {name} {text}"
        self._send_cmd(cmd)

    def _do_read(self):
        name = self._get_name()
        if not name:
            return
        key = self.key_entry.get().strip()
        cmd = f"read {name} {key}" if key else f"read {name}"
        self._send_cmd(cmd)

    def _do_stat(self):
        name = self._get_name()
        if name:
            self._send_cmd(f"stat {name}")

    def _do_chmod(self):
        name = self._get_name()
        perm = self.perm_entry.get().strip()
        if not name or not perm:
            return
        try:
            int(perm, 8)
        except ValueError:
            messagebox.showwarning("Invalid Permission", "Enter an octal permission like 0644 or 0400.")
            return
        self._send_cmd(f"chmod {perm} {name}")

    def _do_rm(self):
        name = self._get_name()
        if name:
            self._send_cmd(f"rm {name}")

    def _do_crash(self):
        name = self._get_name()
        if not name:
            return
        text = self.text_entry.get().strip()
        self._send_cmd(f"crash {name} {text}")


if __name__ == "__main__":
    root = tk.Tk()
    app = VFSGuiApp(root)
    root.mainloop()