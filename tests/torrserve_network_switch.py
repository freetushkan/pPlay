#!/usr/bin/env python3
"""Guard TorrServer protocol detection and network-scoped background workers."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path):
    value = (ROOT / path).read_text(encoding="utf-8")
    if not value:
        raise AssertionError(f"{path} is empty")
    return value


torrserve = read("src/net/torrserve.cpp")
header = read("src/net/torrserve.h")
io = read("src/app/io.cpp")

product_probe = torrserve.index('publicProbe(root + "api/p2play/version")')
silo_probe = torrserve.index('publicProbe(root + "api/system/ping")')
matrix_probe = torrserve.index('publicProbe(root + "echo")')
assert product_probe < silo_probe < matrix_probe, (
    "probe P2Play identity first, then Silo ping, and only then MatriX /echo"
)
assert 'json.value("status", std::string()) == "ok"' in torrserve
print("PASS Silo is detected before probing the MatriX-only /echo route")

assert "void setNetworkActive(bool active);" in header
active_start = torrserve.index("void setNetworkActive(bool active)")
active_end = torrserve.index("bool isFileViewed", active_start)
active = torrserve[active_start:active_end]
assert "g_backgroundSyncEnabled.store(active);" in active
assert "g_viewedJobs.clear();" in active
assert "g_viewedPending.clear();" in active
assert "g_progressJob = {};" in active
assert "An in-flight HTTP" in active
print("PASS switching networks drops queued viewed and playback-progress requests")

queue_start = torrserve.index("void queueViewed(")
queue_end = torrserve.index("// wait: from a worker", queue_start)
assert "if (!g_backgroundSyncEnabled.load()) return;" in torrserve[queue_start:queue_end]
progress_start = torrserve.index("void setFileProgress(")
progress_end = torrserve.index("void flushProgress(", progress_start)
assert "if (!g_backgroundSyncEnabled.load()) return;" in torrserve[progress_start:progress_end]
assert "if (g_viewedJobs.empty())" in torrserve
assert "if (g_progressJob.root.empty())" in torrserve
print("PASS disabled TorrServer workers cannot accept new background jobs and exit after in-flight work")

forget_start = io.index("void Io::forgetNetworks()")
forget_end = io.index("int Io::findNetwork(", forget_start)
forget = io[forget_start:forget_end]
assert "TorrServe::setNetworkActive(torrServeActive);" in forget
assert "NetworkType::TorrServeSilo" in forget and "NetworkType::TorrServe" in forget
print("PASS Io network changes enable TorrServer sync only for the selected TorrServer network")
