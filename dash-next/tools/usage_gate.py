#!/usr/bin/env python3
"""Claude usage pacer. The user wants each 5-hour window used up to LIMIT %, evenly, never beyond.
As a PreToolUse hook it holds a tool call back while usage is ahead of the line from where the window
started to LIMIT at END_EARLY_S before its reset. At STOP % it waits for the next window, or, in the last
allowed window, latches .claude/STOPPED and ends the agent. Only a real reading can stop; an old one
only makes agents wait. Command: usage_gate.py status | selftest"""
import fcntl, json, os, re, subprocess, sys, time
from datetime import datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
C = lambda n: os.path.join(ROOT, ".claude", n)
LATCH, STATE = C("STOPPED"), C("usage.json")
LIMIT, STOP = 90, 89      # calls in flight finish after the last reading: stop one point early
LEAD = 4                  # points an agent may run ahead of the line
END_EARLY_S = 600
WINDOWS = 2               # the window in which this started, and the next one
POLL_S = 120              # faster polling gets the source rate-limited
GROWTH = 1.0              # points per minute assumed since the last reading
HOLD_MAX_S = 10000        # below the hook's timeout in settings.json
OLD_SOURCE = re.compile(r"code/dash(?![-\w])|projects/-home-kao-code-dash(?!-next)|timothydonovan25/dash(?![-\w])|bench-latency")


def iso(s):
    return datetime.fromisoformat(s[:19] + "+00:00").timestamp()


def merge(old, doc, now):
    """New state from a reading. The anchor (t0, p0) marks where the line of this window starts."""
    e = next(x for x in doc["entries"] if x["id"] == "anthropic")
    m = {x["label"]: x for x in e["metrics"]}
    h, w = m["Session (5h)"], m["Weekly (7d)"]
    s = dict(old or {"n": 0, "reset": 0})
    s.update(h5=h["percent"], week=w["percent"], t=iso(e["fetched_at"]), polled=now)
    reset = iso(h["reset_at"]) if h.get("reset_at") else 0
    if reset and abs(reset - s["reset"]) > 1800 and s["t"] < reset:
        s.update(n=s["n"] + 1, reset=reset, t0=s["t"], p0=h["percent"])
    return s


def load(now):
    """Read the state, and refresh it at most every POLL_S. One process at a time."""
    with open(C("usage.lock"), "w") as lk:
        fcntl.flock(lk, fcntl.LOCK_EX)
        try:
            with open(STATE) as f:
                s = json.load(f)
        except (OSError, ValueError):
            s = None
        if s and now - s["polled"] < POLL_S:
            return s
        try:
            out = subprocess.run(["ai-usagebar", "usage", "--json"], capture_output=True, timeout=20, check=True).stdout
            s = merge(s, json.loads(out), now)
        except Exception:
            if s:
                s["polled"] = now
        if s:
            with open(STATE + ".new", "w") as f:
                json.dump(s, f)
            os.replace(STATE + ".new", STATE)
        return s


def verdict(s, now):
    """go | wait | stop"""
    if not s or not s["reset"]:
        return "wait"
    if s["n"] > WINDOWS:
        return "stop"
    if now >= s["reset"]:
        return "stop" if s["n"] >= WINDOWS else "go"       # a new window opens with the next call
    if max(s["h5"], s["week"]) >= STOP:
        return "stop" if s["n"] >= WINDOWS or s["week"] >= STOP else "wait"
    est = s["h5"] + GROWTH * (now - s["t"]) / 60           # the line is for the 5-hour window; the week only has STOP
    span = max(s["reset"] - END_EARLY_S - s["t0"], 1)
    line = s["p0"] + (LIMIT - s["p0"]) * min((now - s["t0"]) / span, 1)
    return "go" if est < min(line + LEAD, STOP) else "wait"


def text(s, now):
    return (f"5-hour {s['h5']}%, weekly {s['week']}%, read {now - s['t']:.0f} s ago, window {s['n']} of {WINDOWS}, "
            f"resets in {(s['reset'] - now) / 60:.0f} min") if s else "no reading"


def hook():
    call = json.load(sys.stdin)
    deny = lambda why: {"hookEventName": "PreToolUse", "permissionDecision": "deny", "permissionDecisionReason": why}
    if OLD_SOURCE.search(json.dumps(call.get("tool_input", {}))):
        return print(json.dumps({"hookSpecificOutput": deny("Clean room: the existing Dash source is off limits. See BRIEF.md.")}))
    end = time.time() + HOLD_MAX_S
    while True:
        now = time.time()
        s = load(now)
        v = verdict(s, now)
        if v == "stop" and not os.path.exists(LATCH):
            with open(LATCH, "w") as f:
                f.write(f"{time.ctime()}: {text(s, now)}\n")
        if os.path.exists(LATCH) or now > end:
            why = f"Usage limit: {text(s, now)}. Stop now."
            return print(json.dumps({"continue": False, "stopReason": why, "hookSpecificOutput": deny(why)}))
        if v == "go":
            return
        time.sleep(20)


def selftest():
    S = dict(n=1, reset=10000, t0=0, p0=70, h5=70, week=30, t=0)
    v = lambda now, **k: verdict({**S, **k}, now)
    assert v(0) == "go" and v(0, h5=75) == "wait" and v(9000, h5=85, t=9000) == "go"
    assert v(100, h5=89, t=100) == "wait" and v(100, h5=89, n=2) == "stop" and v(100, week=89) == "stop"
    assert v(10001, h5=89) == "go" and v(10001, n=2) == "stop" and v(1, n=3) == "stop" and verdict(None, 0) == "wait"
    assert v(100, p0=4, h5=5, week=35, t=100) == "go"
    assert v(4000) == "wait"                               # an old reading holds, it never stops
    doc = lambda p, r, t: {"entries": [{"id": "anthropic", "fetched_at": t, "metrics": [
        {"label": "Session (5h)", "percent": p, "reset_at": r}, {"label": "Weekly (7d)", "percent": 3}]}]}
    a = merge(None, doc(77, "2026-12-27T09:30:00Z", "2026-12-27T07:00:00Z"), 1)
    b = merge(a, doc(80, "2026-12-27T09:30:01Z", "2026-12-27T07:10:00Z"), 2)
    c = merge(b, doc(1, "2026-12-27T14:40:00Z", "2026-12-27T09:41:00Z"), 3)
    assert (a["n"], b["n"], b["p0"], c["n"], c["p0"]) == (1, 1, 77, 2, 1)
    assert OLD_SOURCE.search("cat /home/kao/code/dash/main/x") and not OLD_SOURCE.search("/home/kao/code/dash-next/main")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "status"
    if cmd in ("hook", "selftest"):
        globals()[cmd]()
    else:
        now = time.time()
        s = load(now)
        print(verdict(s, now), text(s, now), "LATCHED" if os.path.exists(LATCH) else "")
