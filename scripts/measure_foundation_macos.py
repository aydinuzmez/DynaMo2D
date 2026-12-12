"""Collect warm-launch and idle timings for a local macOS Foundation build."""

import argparse
from pathlib import Path
import re
import statistics
import subprocess
import time


def cpu_and_rss(pid):
    cpu_time, rss_kib = subprocess.check_output(
        ["ps", "-p", str(pid), "-o", "time=,rss="], text=True
    ).split()
    cpu_seconds = 0.0
    for part in cpu_time.split(":"):
        cpu_seconds = 60 * cpu_seconds + float(part)
    return cpu_seconds, int(rss_kib)


def report_ms(name, samples):
    print(f"{name}_ms median={statistics.median(samples):.3f}, "
          f"range={min(samples):.3f}–{max(samples):.3f}")


def measure(editor, headless, logs):
    logs.mkdir(parents=True, exist_ok=True)
    timings = {name: [] for name in ("startup", "resize", "restore", "shutdown")}
    for index in range(7):
        result = subprocess.run([editor, "--gpu-smoke"], capture_output=True, text=True, timeout=20)
        log = result.stdout + result.stderr
        log_path = logs / f"smoke-{index + 1}.log"
        log_path.write_text(log, encoding="utf-8")
        if result.returncode or "level=error event=gpu" in log:
            raise RuntimeError(f"GPU smoke run failed. See {log_path}")
        for name, samples in timings.items():
            match = re.search(rf"{name}_ns (\d+)", log)
            if match is None:
                raise RuntimeError(f"Missing {name} timing in {log_path}")
            samples.append(int(match[1]) / 1e6)
    for name, samples in timings.items():
        report_ms(name, samples)

    wall = []
    for _ in range(25):
        started = time.perf_counter()
        subprocess.run([headless], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       check=True, timeout=10)
        wall.append((time.perf_counter() - started) * 1000)
    report_ms("headless_process", wall)

    idle_log = logs / "idle.log"
    with idle_log.open("w", encoding="utf-8") as log:
        with subprocess.Popen([editor], stdout=log, stderr=log) as process:
            try:
                time.sleep(3)
                diagnostics = idle_log.read_text(encoding="utf-8")
                if "event=gpu.adapter backend=Metal" not in diagnostics or "level=error event=gpu" in diagnostics:
                    raise RuntimeError(f"Idle viewport did not initialize on Metal. See {idle_log}")
                start = time.monotonic()
                cpu_start, rss = cpu_and_rss(process.pid)
                samples = [rss]
                for _ in range(10):
                    time.sleep(1)
                    cpu_end, rss = cpu_and_rss(process.pid)
                    samples.append(rss)
                duration = time.monotonic() - start
                cpu_delta = cpu_end - cpu_start
                print(f"idle_s={duration:.2f}, cpu_delta_s={cpu_delta:.2f}, "
                      f"cpu_pct={cpu_delta / duration * 100:.2f}, "
                      f"rss_mib_median={statistics.median(samples) / 1024:.2f}, "
                      f"range={min(samples) / 1024:.2f}–{max(samples) / 1024:.2f}")
            finally:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("headless", type=Path)
    parser.add_argument("--logs", type=Path, default=Path("build/stabilization-metrics"))
    options = parser.parse_args()
    measure(options.editor.resolve(), options.headless.resolve(), options.logs)
