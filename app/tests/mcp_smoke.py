# app/tests/mcp_smoke.py -- the MCP smoke (bin/app.sh --mcp-check; docs/app.md "MCP"): a real stdio client starts
# `bin/app.sh --mcp` on a COPY of data/core, then initialize, tools/list, kb_list, kb_open, kb_select, kb_edit (ok and
# refused), kb_shot, kb_undo, kb_save (unchanged = byte-identical file), kb_edit + kb_save (changed), kit_validate,
# kit_build (on a worker), the stress (20 kb_open sent at once: the last one is shown, no stale model), closes stdin and checks the app exits 0 with no ERROR or leak lines in its log. Prints `RESULT: OK (N passed, 0 failed)`.
import json, os, queue, shutil, subprocess, sys, tempfile, threading, time

root = sys.argv[1]
work = os.path.realpath(tempfile.mkdtemp(prefix="kit_app_mcp_smoke."))
data = os.path.join(work, "smoke")   # a mod dir over data/core holding copies of two kits: the files this run writes
os.makedirs(os.path.join(data, "kits"))
for k in ("bench", "anvil"):
    shutil.copy(os.path.join(root, "data", "core", "kits", k + ".kit.json"), os.path.join(data, "kits"))
bench = os.path.join(data, "kits", "bench.kit.json")
anvil = os.path.join(data, "kits", "anvil.kit.json")
orig_bench, orig_anvil = open(bench, "rb").read(), open(anvil, "rb").read()

proc = subprocess.Popen([os.path.join(root, "bin", "app.sh"), "--mcp", "--data=" + data, "--kit=core:bench"],
                        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
lines, err_lines = queue.Queue(), []
threading.Thread(target=lambda: [lines.put(l) for l in proc.stdout], daemon=True).start()
threading.Thread(target=lambda: [err_lines.append(l) for l in proc.stderr], daemon=True).start()

passed, failed, next_id = 0, 0, [0]
def check(name, cond, detail=""):
    global passed, failed
    if cond: passed += 1
    else:
        failed += 1
        print("FAIL", name, detail)

def rpc(method, params=None, timeout=60):
    next_id[0] += 1
    msg = {"jsonrpc": "2.0", "id": next_id[0], "method": method}
    if params is not None: msg["params"] = params
    proc.stdin.write(json.dumps(msg) + "\n")
    proc.stdin.flush()
    while True:
        try: line = lines.get(timeout=timeout)
        except queue.Empty: return {"error": {"message": "timeout waiting for " + method}}
        try: reply = json.loads(line)
        except ValueError:
            check("stdout carries only JSON-RPC", False, line.strip())
            continue
        if reply.get("id") == next_id[0]: return reply

def tool(name, args=None):
    r = rpc("tools/call", {"name": name, "arguments": args or {}})
    return r.get("result", {}).get("structuredContent", {"ok": False, "errors": [r.get("error")]}), r.get("result", {}).get("isError")

r = rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "smoke", "version": "1"}}, timeout=180)
check("initialize", r.get("result", {}).get("serverInfo", {}).get("name") == "kitbash-app", r)
names = [t["name"] for t in rpc("tools/list").get("result", {}).get("tools", [])]
for n in ["kit_validate", "kit_describe", "kit_edit", "kit_build", "kb_list", "kb_open", "kb_select", "kb_edit", "kb_undo",
          "kb_redo", "kb_save", "kb_rebuild", "kb_view", "kb_frame", "kb_shot", "kb_state"]:
    check("tools/list has " + n, n in names)
a, _ = tool("kb_list")
check("kb_list", a.get("ok") and "core:bench" in a.get("kits", []) and a.get("styles") and a.get("town_plans"), a)
a, _ = tool("kb_open", {"kit": "core:bench"})
parts = a.get("parts", [])
check("kb_open", a.get("ok") and a.get("file") == bench and len(parts) > 2, a)
part = parts[0] if parts else "?"
a, _ = tool("kb_select", {"part": part})
check("kb_select", a.get("ok") and a.get("selected") == part, a)
a, _ = tool("kb_edit", {"ops": [{"op": "move", "id": part, "delta": [0, 0.1, 0]}]})
check("kb_edit", a.get("ok") and a.get("dirty") is True, a)
a, is_err = tool("kb_edit", {"ops": [{"op": "move", "id": "nope", "delta": [0, 0.1, 0]}]})
check("kb_edit refused", is_err and not a.get("ok") and "no part nope" in a["errors"][0]["message"], a)
shot = os.path.join(work, "shot.png")
a, _ = tool("kb_shot", {"out": shot, "panel": True})
png = open(shot, "rb").read(32) if os.path.exists(shot) else b""
check("kb_shot", a.get("ok") and a.get("path") == shot and png[:8] == b"\x89PNG\r\n\x1a\n" and a.get("width", 0) > 0, a)
a, _ = tool("kb_undo")
check("kb_undo", a.get("ok") and a.get("dirty") is False, a)
a, _ = tool("kb_save")
check("kb_save unchanged", a.get("ok") and open(bench, "rb").read() == orig_bench, a)
a, _ = tool("kb_edit", {"ops": [{"op": "move", "id": part, "delta": [0, 0.1, 0]}]})
a2, _ = tool("kb_save")
saved = json.loads(open(bench).read())
at = [p for p in saved["parts"] if p["id"] == part][0].get("at", [0, 0, 0])
before = [p for p in json.loads(orig_bench)["parts"] if p["id"] == part][0].get("at", [0, 0, 0])
check("kb_save changed", a.get("ok") and a2.get("ok") and abs(at[1] - before[1] - 0.1) < 1e-9, (a, a2, at, before))
check("kb_save keeps other kits", open(anvil, "rb").read() == orig_anvil)
check("kb_save canonical", open(bench).read().startswith('{\n  "category"') and open(bench).read().endswith("}\n"))
a, _ = tool("kit_validate", {"file": bench})
check("kit_validate", a.get("ok") and a.get("errors") == [], a)
a, is_err = tool("kit_validate", {"file": bench, "nope": 1})
check("unknown param refused", is_err and a["errors"][0]["path"] == "params.nope", a)

a, _ = tool("kit_describe")
check("kit_describe", a.get("ok") and "core:box" in a.get("primitives", {}) and "set_param" in a.get("edit_ops", []), a.get("errors"))
out = os.path.join(work, "anvil_out.json")
a, _ = tool("kit_edit", {"file": anvil, "out": out, "ops": [{"op": "duplicate", "id": json.loads(orig_anvil)["parts"][0]["id"]}]})
check("kit_edit (file, out)", a.get("ok") and a.get("added") and os.path.exists(out) and open(anvil, "rb").read() == orig_anvil, a)
a, _ = tool("kb_open", {"kit": "core:wood_wall"})
a2, _ = tool("kb_edit", {"ops": [{"op": "set_instance_param", "key": "height", "value": 3.6}]})
check("kb_edit set_instance_param (an instance)", a.get("ok") and a2.get("ok") and a2.get("dirty"), (a, a2))
a, _ = tool("kb_state", {"doc": True})
check("kb_state", a.get("ok") and a.get("doc", {}).get("params", {}).get("height") == 3.6 and a.get("triangles", 0) > 0, a.get("errors"))
a, _ = tool("kb_open", {"plan": "core:hamlet_crossroads"})
check("kb_open plan", a.get("ok") and a.get("plan") == "core:hamlet_crossroads", a)

a, _ = tool("kit_build", {"file": anvil})
glbs = list(a.get("built", {}).values())
check("kit_build (a worker builds it)", a.get("ok") and glbs and all(os.path.getsize(g) > 0 for g in glbs), a)

# the stress: 20 kb_open sent at once, all but the last with wait=false; the last one wins, nothing older lands after
kits = [k for k in tool("kb_list")[0].get("kits", []) if k != "core:forge"][:19] + ["core:forge"]
first = next_id[0] + 1
for i, k in enumerate(kits):
    next_id[0] += 1
    args = {"kit": k} if i == len(kits) - 1 else {"kit": k, "wait": False}
    proc.stdin.write(json.dumps({"jsonrpc": "2.0", "id": next_id[0], "method": "tools/call",
                                 "params": {"name": "kb_open", "arguments": args}}) + "\n")
proc.stdin.flush()
got = {}
while len(got) < len(kits):
    try: reply = json.loads(lines.get(timeout=120))
    except queue.Empty: break
    if isinstance(reply.get("id"), int) and reply["id"] >= first: got[reply["id"]] = reply
last = got.get(next_id[0], {}).get("result", {}).get("structuredContent", {})
check("stress: 20 kb_open answered", len(got) == len(kits), len(got))
check("stress: the last kb_open answers once built", last.get("ok") and last.get("shown") == "core:forge" and not last.get("pending"), last)
time.sleep(2)   # a superseded build that lands late must not take the view
a, _ = tool("kb_state")
check("stress: no stale model", a.get("kit") == "core:forge" and a.get("shown") == "core:forge" and a.get("triangles", 0) > 0, a)

proc.stdin.close()
try: code = proc.wait(timeout=60)
except subprocess.TimeoutExpired:
    proc.kill()
    code = "timeout"
check("closing stdin ends the app (exit 0)", code == 0, code)
log = next((l.split("log ", 1)[1].strip() for l in err_lines if "kit-app-mcp: log " in l), None)
text = open(log).read() if log and os.path.exists(log) else ""
bad = [l for l in text.splitlines() if l.startswith(("ERROR", "SCRIPT ERROR")) or "kit_app: ERROR" in l or "leaked" in l.lower()]
check("log has no ERROR / leak lines", text and not bad, bad[:5] or "no log")
if os.path.exists(shot):   # kept for a look: build-app/shots/mcp.png
    keep = os.path.join(root, "build-app", "shots", "mcp.png")
    os.makedirs(os.path.dirname(keep), exist_ok=True)
    shutil.copy(shot, keep)
    print("kit_app mcp: shot", keep)
if failed == 0:
    shutil.rmtree(work, ignore_errors=True)
    if log: os.remove(log)
else: print("evidence kept:", work, log)
print("RESULT: %s (%d passed, %d failed)" % ("OK" if failed == 0 else "FAILED", passed, failed))
sys.exit(0 if failed == 0 else 1)
