#!/usr/bin/env python3
"""Claude usage gate. As a PreToolUse hook: slows agents from SLOW %, stops them at STOP %.
As a command: `usage_gate.py status` prints usage; `usage_gate.py watch` exits at STOP %.
The user's hard limit is 85 %. Agents stop at 82 so that calls in flight stay under it.
A stop is latched in .claude/STOPPED; only the user removes that file."""
import json, os, re, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LATCH = os.path.join(ROOT, ".claude", "STOPPED")
CACHE = os.path.join(ROOT, ".claude", "usage.json")
SLOW, SLOWER, STOP = 65, 75, 82
MAX_AGE_S = 600  # a reading older than this is no reading: stop rather than guess
OLD_SOURCE = re.compile(r"code/dash(?![-\w])|projects/-home-kao-code-dash(?!-next)|timothydonovan25/dash(?![-\w])")


def parse(doc):
    e = next(x for x in doc["entries"] if x["id"] == "anthropic")
    if e.get("error"):
        raise ValueError(e["error"])
    m = {x["label"]: x["percent"] for x in e["metrics"]}
    return {"h5": m["Session (5h)"], "week": m["Weekly (7d)"], "t": time.time()}


def usage():
    try:
        with open(CACHE) as f:
            old = json.load(f)
    except (OSError, ValueError):
        old = None
    if old and time.time() - old["t"] < 30:
        return old
    try:
        out = subprocess.run(["ai-usagebar", "usage", "--json"], capture_output=True, timeout=20, check=True).stdout
        new = parse(json.loads(out))
    except Exception:
        return old if old and time.time() - old["t"] < MAX_AGE_S else None
    tmp = f"{CACHE}.{os.getpid()}"
    with open(tmp, "w") as f:
        json.dump(new, f)
    os.replace(tmp, CACHE)
    return new


def verdict(u):
    """(action, seconds to sleep)"""
    top = max(u["h5"], u["week"]) if u else 100
    if top >= STOP:
        return "stop", 0
    return ("slow", 45) if top >= SLOWER else ("slow", 15) if top >= SLOW else ("go", 0)


def check():
    u = usage()
    text = f"5-hour {u['h5']}%, weekly {u['week']}%" if u else "usage could not be read"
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
    assert verdict({"h5": 10, "week": 64}) == ("go", 0)
    assert verdict({"h5": 65, "week": 0})[1] < verdict({"h5": 0, "week": 75})[1]
    assert verdict({"h5": 0, "week": 82})[0] == "stop" and verdict(None)[0] == "stop"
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
