#!/usr/bin/env python3
"""Run MODE 0/1/2 on a harvest trace with the firmware's own C scheduler (ctypes).

  python tools/sim/sim.py tools/sim/traces/office_week.csv --repeat 2 --plot sim.png

Trace CSV: time_s,P_in_uW (step-hold, repeated --repeat times). The node's AppConfig
defaults come from cfg_defaults(); --cap-mF/--e-cycle/--p-sleep/--p-leak override
both the plant and the node so they agree.
"""
import argparse, csv, ctypes as C, math, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "..", "src")
LIB = os.path.join(HERE, "build", "libeno" + (".dll" if os.name == "nt" else ".so"))
C_FILES = ["app_config.c", "energy_model.c", "scheduler.c"]


class AppConfig(C.Structure):  # mirrors src/app_config.h
    _fields_ = [("version", C.c_uint16), ("crc16", C.c_uint16), ("mode", C.c_uint8), ("debug", C.c_uint8),
                ("lograte", C.c_uint16), ("period_s", C.c_uint32), ("thrv_mV", C.c_uint16 * 3),
                ("thr_ih_x10", C.c_uint16), ("thrt_s", C.c_uint32 * 6), ("cap_mF", C.c_uint32),
                ("vlim_mV", C.c_uint16 * 4), ("tlim_s", C.c_uint32 * 3), ("alpha", C.c_float),
                ("n_slots", C.c_uint16), ("horizon", C.c_uint16), ("f_target", C.c_float), ("k_gain", C.c_float),
                ("ein_w", C.c_uint16), ("ein_lambda", C.c_float), ("k_cal", C.c_float), ("e_cycle_uJ", C.c_float),
                ("p_sleep_uW", C.c_float), ("p_leak_uW", C.c_float), ("neh_write", C.c_uint8),
                ("neh_reg", C.c_uint8 * 5), ("nehauto_en", C.c_uint8), ("fport_up", C.c_uint8),
                ("fport_dl", C.c_uint8), ("nehauto_x10", C.c_uint16 * 3)]


class SchedMeas(C.Structure):
    _fields_ = [("uptime_s", C.c_uint32), ("v_mV", C.c_uint16), ("ih_x10", C.c_uint16), ("neh_ok", C.c_bool)]


class Decision(C.Structure):
    _fields_ = [("send", C.c_bool), ("sleep_s", C.c_uint32), ("state", C.c_uint8)]


class CtxOut(C.Structure):  # output prefix of SchedCtx
    _fields_ = [("p_in_uW", C.c_float), ("p_trend_uW", C.c_float), ("p_hat_uW", C.c_float),
                ("e_store_uJ", C.c_float), ("e_usable_uJ", C.c_float), ("e_target_uJ", C.c_float),
                ("k_cal", C.c_float)]


def load_lib():
    srcs = [os.path.join(SRC, f) for f in C_FILES]
    if not os.path.exists(LIB) or any(os.path.getmtime(s) > os.path.getmtime(LIB) for s in srcs):
        gcc = shutil.which("gcc") or sys.exit("gcc not found on PATH (needed to build %s)" % LIB)
        os.makedirs(os.path.dirname(LIB), exist_ok=True)
        subprocess.check_call([gcc, "-std=c99", "-O2", "-shared", "-fPIC", "-I", SRC, "-o", LIB] + srcs + ["-lm"])
    lib = C.CDLL(LIB)
    lib.cfg_defaults.argtypes = [C.POINTER(AppConfig)]
    lib.cfg_valid.argtypes = [C.POINTER(AppConfig)]
    lib.scheduler_init.argtypes = [C.c_void_p, C.POINTER(AppConfig)]
    lib.scheduler_decide.argtypes = [C.POINTER(AppConfig), C.POINTER(SchedMeas), C.c_void_p]
    lib.scheduler_decide.restype = Decision
    return lib


def read_trace(path):
    with open(path, newline="") as f:
        rows = [(int(float(r[0])), float(r[1])) for r in csv.reader(f) if r and r[0][0].isdigit()]
    rows.sort()
    period = rows[-1][0] + (rows[-1][0] - rows[-2][0])  # last step lasts like the one before
    return rows, period


def p_at(rows, period, t):
    t %= period
    lo, hi = 0, len(rows) - 1
    while lo < hi:  # last row with time <= t
        mid = (lo + hi + 1) // 2
        if rows[mid][0] <= t:
            lo = mid
        else:
            hi = mid - 1
    return rows[lo][1]


def simulate(lib, cfg, mode, rows, period, dur, a):
    cfg.mode = mode
    ctx = C.create_string_buffer(C.c_uint32.in_dll(lib, "sched_ctx_size").value)
    out = CtxOut.from_buffer(ctx)
    lib.scheduler_init(ctx, C.byref(cfg))
    e_of = lambda v: 0.5 * cfg.cap_mF * v * v * 1e-3  # uJ, v in mV
    v_of = lambda e: math.sqrt(max(e, 0.0) * 2000.0 / cfg.cap_mF)
    e, e_max = e_of(a.v0), e_of(a.vmax_hw)
    vl = list(cfg.vlim_mV)
    t = up = 0
    dead = False
    m = dict(tx=0, gaps=[], last_tx=0, t_crit=0, t_full=0, t_dead=0, e_harv=0.0, e_waste=0.0)
    series = []
    while t < dur:
        v = v_of(e)
        if dead or v < a.v_brownout:  # node off until it can boot again
            dead = v < a.v_brownout + 200
            if not dead:
                lib.scheduler_init(ctx, C.byref(cfg))  # reboot: RAM state lost
                up = 0
            sleep, send, state = 60, False, -1
        else:
            p = p_at(rows, period, t)
            ih = p / (v * 1e-3) * 10.0 * a.ih_scale
            d = lib.scheduler_decide(C.byref(cfg), C.byref(SchedMeas(up, int(v + 0.5), min(int(ih + 0.5), 65535), True)), ctx)
            sleep, send, state = d.sleep_s, d.send, d.state
            if send:
                e -= cfg.e_cycle_uJ
                m["tx"] += 1
                m["gaps"].append(t - m["last_tx"])
                m["last_tx"] = t
        series.append((t, v, sleep, state, out.p_hat_uW))
        for s in range(0, sleep, 60):  # plant: 60 s Euler steps
            p = p_at(rows, period, t + s)
            v = v_of(e)
            m["t_crit"] += 60 * (v < vl[2])
            m["t_full"] += 60 * (v >= vl[3])
            m["t_dead"] += 60 * (dead or v < a.v_brownout)
            m["e_harv"] += p * 60
            load = (cfg.p_leak_uW if dead else cfg.p_sleep_uW + cfg.p_leak_uW) * 60
            e += p * 60 - load
            if e > e_max:
                m["e_waste"] += e - e_max
                e = e_max
            e = max(e, 0.0)
        t += sleep
        up += sleep
    m["gaps"].append(t - m["last_tx"])
    days = t / 86400
    return dict(mode=mode, up_day=m["tx"] / days, max_gap_h=max(m["gaps"]) / 3600,
                crit_pct=100 * m["t_crit"] / t, full_pct=100 * m["t_full"] / t, dead_pct=100 * m["t_dead"] / t,
                eff_pct=100 * (1 - m["e_waste"] / m["e_harv"]) if m["e_harv"] else 0.0,
                dv_day=(v_of(e) - a.v0) / days), series


def plot(results, path):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(3, 1, sharex=True, figsize=(12, 8))
    for r, s in results:
        t = [x[0] / 86400 for x in s]
        ax[0].plot(t, [x[1] / 1000 for x in s], label="MODE %d" % r["mode"])
        ax[1].step(t, [x[2] for x in s], where="post")
        ax[2].step(t, [x[3] for x in s], where="post")
    ax[0].set_ylabel("V (V)")
    ax[1].set_ylabel("T_next (s)")
    ax[2].set_ylabel("state")
    ax[2].set_xlabel("day")
    ax[0].legend()
    for x in ax:
        x.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(path, dpi=120)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("trace")
    ap.add_argument("--repeat", type=int, default=1, help="run the trace this many times back to back")
    ap.add_argument("--modes", default="0,1,2")
    ap.add_argument("--v0", type=float, default=3200, help="initial Vcap, mV")
    ap.add_argument("--vmax-hw", type=float, default=3800, help="NEH7100 stops charging at this V, mV")
    ap.add_argument("--v-brownout", type=float, default=1800, help="node off below this V, mV")
    ap.add_argument("--ih-scale", type=float, default=1.0, help="measured I_h / true I_h")
    ap.add_argument("--cap-mF", type=int)
    ap.add_argument("--e-cycle", type=float, help="uJ")
    ap.add_argument("--p-sleep", type=float, help="uW")
    ap.add_argument("--p-leak", type=float, help="uW")
    ap.add_argument("--plot", help="write V(t), T_next(t), state(t) to this PNG")
    a = ap.parse_args()

    lib = load_lib()
    cfg = AppConfig()
    lib.cfg_defaults(C.byref(cfg))
    assert list(cfg.nehauto_x10) == [200, 1000, 2500] and cfg.fport_dl == 10, "AppConfig mirror out of date"
    for opt, field in (("cap_mF", "cap_mF"), ("e_cycle", "e_cycle_uJ"), ("p_sleep", "p_sleep_uW"), ("p_leak", "p_leak_uW")):
        if getattr(a, opt) is not None:
            setattr(cfg, field, getattr(a, opt))
    assert lib.cfg_valid(C.byref(cfg)), "invalid parameters"

    rows, period = read_trace(a.trace)
    results = [simulate(lib, cfg, int(md), rows, period, period * a.repeat, a) for md in a.modes.split(",")]
    print("mode  uplink/day  max_gap_h  crit_%  full_%  dead_%  eff_%  dV/day_mV")
    for r, _ in results:
        print("%4d  %10.1f  %9.2f  %6.1f  %6.1f  %6.1f  %5.1f  %9.1f" % (
            r["mode"], r["up_day"], r["max_gap_h"], r["crit_pct"], r["full_pct"], r["dead_pct"], r["eff_pct"], r["dv_day"]))
    if a.plot:
        plot(results, a.plot)
        print("plot:", a.plot)


if __name__ == "__main__":
    main()
