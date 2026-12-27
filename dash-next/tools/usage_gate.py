#!/usr/bin/env python3
"""Claude usage gate. As a PreToolUse hook: slows agents from SLOW %, stops them at STOP %.
As a command: `usage_gate.py status` prints usage; `usage_gate.py watch` exits at STOP %.
The user's hard limit is 85 %. Agents stop at 82 so that calls in flight stay under it.
A stop is latched in .claude/STOPPED; only the user removes that file."""
import json, os, re, subprocess, sys, time
from datetime import datetime

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LATCH = os.path.join(ROOT, ".claude", "STOPPED")
CACHE = os.path.join(ROOT, ".claude", "usage.json")
SLOW, SLOWER, STOP = 65, 75, 82
MAX_AGE_S = 900  # a reading older than this is no reading: stop rather than guess
POLL_S = 90      # polling every 30 s got the source rate-limited, and it then repeats old numbers
GROWTH = 2.0     # % per minute seen with three agents: added for the age of the reading
OLD_SOURCE = re.compile(r"code/dash(?![-\w])|projects/-home-kao-code-dash(?!-next)|timothydonovan25/dash(?![-\w])")


def parse(doc):
    e = next(x for x in doc["entries"] if x["id"] == "anthropic")
    if e.get("error"):
        raise ValueError(e["error"])
    m = {x["label"]: x["percent"] for x in e["metrics"]}
    return {"h5": m["Session (5h)"], "week": m["Weekly (7d)"],
            "t": datetime.fromisoformat(e["fetched_at"][:19] + "+00:00").timestamp(), "polled": time.time()}


def usage():
    try:
        with open(CACHE) as f:
            old = json.load(f)
    except (OSError, ValueError):
        old = None
    if old and time.time() - old.get("polled", 0) < POLL_S:
        return old
    try:
        out = subprocess.run(["ai-usagebar", "usage", "--json"], capture_output=True, timeout=20, check=True).stdout
        new = parse(json.loads(out))
    except Exception:
        return old
    tmp = f"{CACHE}.{os.getpid()}"
    with open(tmp, "w") as f:
        json.dump(new, f)
    os.replace(tmp, CACHE)
    return new


def estimate(u, now=None):
    """The higher window, plus what may have been used since the reading was taken."""
    age = (now or time.time()) - u["t"] if u else MAX_AGE_S
    return 100 if age >= MAX_AGE_S else max(u["h5"] + GROWTH * age / 60, u["week"])


def verdict(u, now=None):
    """(action, seconds to sleep)"""
    top = estimate(u, now)
    if top >= STOP:
        return "stop", 0
    return ("slow", 45) if top >= SLOWER else ("slow", 15) if top >= SLOW else ("go", 0)


def check():
    u = usage()
    text = f"5-hour {u['h5']}%, weekly {u['week']}%, read {time.time() - u['t']:.0f} s ago, 5-hour now at most ~{estimate(u):.0f}%" if u else "usage could not be read"
    act, nap = verdict(u)
    if act == "stop" and not os.path.exists(LATCH):
        with open(LATCH, "w") as f:
            f.write(f"{time.ctime()}: {text}\n")
    return ("stop", 0, text) if os.path.exists(LATCH) else (act, nap, text)


def hook():
    call = json.load(sys.stdin)
    if OLD_SOURCE.search(json.dumps(call.get("tool_input", {}))):
        print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", "permissionDecision": "deny",
              "permissionDecisionReason": "Clean room: the existing Dash source is off limits. See BRIEF.md."}}))
        return
    act, nap, text = check()
    if act == "stop":
        print(json.dumps({"continue": False, "stopReason": f"Usage limit: {text}. All work stops.",
              "hookSpecificOutput": {"hookEventName": "PreToolUse", "permissionDecision": "deny",
              "permissionDecisionReason": f"Usage limit: {text}. Stop now."}}))
    elif act == "slow":
        time.sleep(nap)
        print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", "additionalContext":
              f"Usage is {text}. Work stops without warning at {STOP}%. Start nothing new. "
              "Finish the present piece, keep the build passing, commit, update STATUS.md."}}))


def selftest():
    at = lambda h5, week, age=0: verdict({"h5": h5, "week": week, "t": 1000}, 1000 + age)
    assert at(10, 64) == ("go", 0) and at(65, 0)[1] < at(0, 75)[1]
    assert at(0, 82)[0] == "stop" and verdict(None)[0] == "stop"
    assert at(59, 32, 240)[0] == "slow" and at(75, 0, 240)[0] == "stop" and at(1, 1, 900)[0] == "stop"
    assert OLD_SOURCE.search("cat /home/kao/code/dash/main/x") and OLD_SOURCE.search("ls ~/code/dash")
    assert not OLD_SOURCE.search("/home/kao/code/dash-next/main")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "status"
    if cmd == "hook":
        hook()
    elif cmd == "selftest":
        selftest()
    elif cmd == "watch":
        while check()[0] != "stop":
            time.sleep(60)
        print("STOP:", check()[2])
    else:
        print(*check())
