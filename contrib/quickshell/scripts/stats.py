#!/usr/bin/env python3
"""Stream system, GPU and Shale compositor stats as one JSON line every 2s.

GPU load comes from DRM fdinfo (per-client engine busy time), which works
for i915/xe/amdgpu without root. Only the user's own processes are visible,
which covers the compositor and desktop apps.
"""
import glob, json, os, re, subprocess, sys, time
from pathlib import Path

SHALEC = str(Path(__file__).resolve().parent / "shalec")
ENGINE = re.compile(r"drm-engine-([\w-]+):\s*(\d+) ns")


def cpu_times():
    return list(map(int, open("/proc/stat").readline().split()[1:9]))


def temp():
    for d in glob.glob("/sys/class/hwmon/hwmon*"):
        try:
            if open(d + "/name").read().strip() in ("coretemp", "k10temp", "zenpower", "cpu_thermal"):
                return int(open(d + "/temp1_input").read()) / 1000
        except OSError:
            pass
    return 0


def gpu_clients():
    """{(pdev, client_id): (pid, {engine: ns})}"""
    clients = {}
    for f in glob.glob("/proc/[0-9]*/fdinfo/*"):
        try:
            text = open(f).read()
        except OSError:
            continue
        if "drm-engine-" not in text:
            continue
        cid = re.search(r"drm-client-id:\s*(\d+)", text)
        pdev = re.search(r"drm-pdev:\s*(\S+)", text)
        key = (pdev.group(1) if pdev else "", cid.group(1) if cid else f)
        clients[key] = (f.split("/")[2], {n: int(v) for n, v in ENGINE.findall(text)})
    return clients


def gpu_freq():
    for card in sorted(glob.glob("/sys/class/drm/card[0-9]")):
        for act, mx in (("gt/gt0/rps_act_freq_mhz", "gt/gt0/rps_max_freq_mhz"), ("gt_act_freq_mhz", "gt_max_freq_mhz")):
            try:
                return int(open(f"{card}/{act}").read()), int(open(f"{card}/{mx}").read())
            except OSError:
                pass
        try:  # amdgpu reports utilisation directly
            return None, int(open(f"{card}/device/gpu_busy_percent").read())
        except OSError:
            pass
    return 0, 0


REAL_FS = {"ext2", "ext3", "ext4", "xfs", "btrfs", "f2fs", "zfs", "bcachefs", "vfat", "exfat",
           "ntfs", "ntfs3", "fuseblk", "jfs", "reiserfs", "nilfs2", "erofs", "nfs", "nfs4", "cifs", "smb3"}


def mounts():
    """Real filesystems, one entry per source (bind mounts and repeated
    mounts of the same device are skipped)."""
    seen, out = set(), []
    try:
        lines = open("/proc/mounts").read().splitlines()
    except OSError:
        return out
    for line in lines:
        parts = line.split()
        if len(parts) < 3:
            continue
        source, target, fstype = parts[0], parts[1].replace("\\040", " "), parts[2]
        if fstype not in REAL_FS or source in seen:
            continue
        seen.add(source)
        try:
            st = os.statvfs(target)
        except OSError:
            continue
        total = st.f_blocks * st.f_frsize
        if total <= 0:
            continue
        used = (st.f_blocks - st.f_bfree) * st.f_frsize
        out.append({"mount": target, "fs": fstype, "source": source,
                    "used": used / 1e9, "total": (used + st.f_bavail * st.f_frsize) / 1e9})
    return sorted(zfs_adjust(out), key=lambda m: m["mount"])


def zfs_adjust(entries):
    """ZFS: use `zfs list` usage (includes children and snapshots), label the
    pool's health, and hide parent datasets whose space is almost entirely one
    mounted child (e.g. tank and tank/data above tank/home/omega24)."""
    if not any(m["fs"] == "zfs" for m in entries):
        return entries
    try:
        rows = subprocess.run(["zfs", "list", "-Hp", "-o", "name,used,avail"], capture_output=True, text=True, timeout=2).stdout
        pools = subprocess.run(["zpool", "list", "-Hp", "-o", "name,health"], capture_output=True, text=True, timeout=2).stdout
    except Exception:
        return entries
    usage = {}
    for row in rows.splitlines():
        name, used, avail = row.split("\t")
        usage[name] = (int(used), int(avail))
    health = dict(row.split("\t") for row in pools.splitlines() if "\t" in row)
    mounted = {m["source"] for m in entries if m["fs"] == "zfs"}
    out = []
    for m in entries:
        if m["fs"] != "zfs" or m["source"] not in usage:
            out.append(m)
            continue
        used, avail = usage[m["source"]]
        children = [c for c in mounted if c.startswith(m["source"] + "/")]
        if any(usage.get(c, (0, 0))[0] >= 0.95 * used for c in children):
            continue
        pool = m["source"].split("/")[0]
        m.update(used=used / 1e9, total=(used + avail) / 1e9,
                 fs=f"zfs · {pool} {health.get(pool, '').lower()}".strip())
        out.append(m)
    return out


TICKS = os.sysconf("SC_CLK_TCK")
PAGE = os.sysconf("SC_PAGE_SIZE")


def proc_times():
    """{pid: (cpu_ticks, rss_bytes)} for all visible processes."""
    out = {}
    for d in os.listdir("/proc"):
        if not d.isdigit():
            continue
        try:
            stat = open(f"/proc/{d}/stat").read()
            fields = stat[stat.rindex(")") + 2:].split()
            # utime, stime are fields 14 and 15 (index 11, 12 after the name)
            ticks = int(fields[11]) + int(fields[12])
            rss = int(open(f"/proc/{d}/statm").read().split()[1]) * PAGE
            out[d] = (ticks, rss)
        except (OSError, ValueError, IndexError):
            pass
    return out


def processes(prev, now, dt):
    """Top processes by CPU (% of one core, like top) and by memory."""
    rows = []
    for pid, (ticks, rss) in now.items():
        old = prev.get(pid)
        cpu = 100 * (ticks - old[0]) / TICKS / dt if old and dt > 0 else 0.0
        rows.append((pid, cpu, rss))
    def row(r):
        return {"pid": int(r[0]), "name": comm(r[0]), "cpu": round(r[1], 1), "mem": round(r[2] / 1048576, 1)}
    by_cpu = [row(r) for r in sorted(rows, key=lambda r: -r[1])[:12]]
    by_mem = [row(r) for r in sorted(rows, key=lambda r: -r[2])[:12]]
    return {"count": len(rows), "byCpu": by_cpu, "byMem": by_mem}


def comm(pid):
    try:
        name = open(f"/proc/{pid}/comm").read().strip()
        if name.startswith("ld-linux"):
            # Launched through the dynamic loader: name it after the program.
            args = open(f"/proc/{pid}/cmdline").read().split("\0")
            rest, skip = [], False
            for a in args[1:]:
                if skip:
                    skip = False
                elif a in ("--library-path", "--preload", "--audit", "--argv0"):
                    skip = True
                elif a and not a.startswith("-"):
                    rest.append(a)
            name = os.path.basename(rest[0]) if rest else name
        return name
    except OSError:
        return "?"


def shale():
    def q(*args):
        try:
            out = subprocess.run([SHALEC, "query", *args], capture_output=True, text=True, timeout=1).stdout
            return json.loads(out)
        except Exception:
            return None
    perf, effects, windows = q("--perf"), q("--effects"), q("--windows")
    if not perf:
        return None
    windows = windows or []
    return {
        "fps": perf.get("fps", 0), "frames": perf.get("frames", 0), "uptime": perf.get("uptime_s", 0),
        "commitAvg": perf.get("commit_us", {}).get("avg", 0) / 1000, "commitMax": perf.get("commit_us", {}).get("max", 0) / 1000,
        "blurNodes": perf.get("blur_nodes_active", 0),
        "renderer": (effects or {}).get("renderer", "?"), "scenefx": (effects or {}).get("scenefx_version", ""),
        "blur": (effects or {}).get("blur", {}).get("enabled", False), "blurStrength": (effects or {}).get("blur", {}).get("strength", 0),
        "corner": (effects or {}).get("corner", {}).get("configured_radius", 0),
        "animations": (effects or {}).get("animation", {}).get("enabled", False),
        "windows": len(windows), "visible": sum(1 for w in windows if w.get("visible")),
        "floating": sum(1 for w in windows if w.get("state") == "floating"),
    }


prev_cpu, prev_gpu, prev_t = None, gpu_clients(), time.monotonic()
prev_procs, prev_procs_t = proc_times(), time.monotonic()
while True:
    time.sleep(2)
    c = cpu_times()
    m = {l.split(":")[0]: int(l.split()[1]) for l in open("/proc/meminfo")}
    s = os.statvfs("/")
    cpu = 0
    if prev_cpu and sum(c) > sum(prev_cpu):
        cpu = 100 * (1 - ((c[3] + c[4]) - (prev_cpu[3] + prev_cpu[4])) / (sum(c) - sum(prev_cpu)))
    prev_cpu = c

    now, gpu = time.monotonic(), gpu_clients()
    dt_ns = (now - prev_t) * 1e9
    engines, per_proc = {}, {}
    for key, (pid, eng) in gpu.items():
        old = prev_gpu.get(key, (pid, eng))[1]
        for name, ns in eng.items():
            delta = max(0, ns - old.get(name, ns))
            engines[name] = engines.get(name, 0) + delta
            per_proc[pid] = per_proc.get(pid, 0) + delta
    prev_gpu, prev_t = gpu, now
    pct = lambda ns: min(100.0, 100 * ns / dt_ns)
    by_name = {}
    for pid, ns in per_proc.items():
        by_name[comm(pid)] = by_name.get(comm(pid), 0) + pct(ns)
    act, mx = gpu_freq()
    procs_now, procs_t = proc_times(), time.monotonic()
    procs = processes(prev_procs, procs_now, procs_t - prev_procs_t)
    prev_procs, prev_procs_t = procs_now, procs_t
    print(json.dumps({
        "cpu": cpu,
        "memUsed": (m["MemTotal"] - m["MemAvailable"]) / 1048576, "memTotal": m["MemTotal"] / 1048576,
        "diskUsed": (s.f_blocks - s.f_bfree) * s.f_frsize / 1e9, "diskTotal": s.f_blocks * s.f_frsize / 1e9,
        "temp": temp(), "uptime": float(open("/proc/uptime").read().split()[0]),
        "gpu": {
            "render": pct(engines.get("render", 0)), "video": pct(engines.get("video", 0) + engines.get("video-enhance", 0)),
            "copy": pct(engines.get("copy", 0)), "compute": pct(engines.get("compute", 0)),
            "freq": act or 0, "maxFreq": mx or 0,
            "clients": sorted(({"name": n, "pct": round(v, 1)} for n, v in by_name.items() if v >= 0.1), key=lambda x: -x["pct"])[:6],
        },
        "mounts": mounts(),
        "processes": procs,
        "shale": shale(),
    }), flush=True)
