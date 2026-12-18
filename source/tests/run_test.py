"""End-to-end test of PandaMartViceNet.asi's logic (built for Linux with -DPMVN_TEST) against a fake ViceNet."""
import json, os, subprocess, sys, threading, time, datetime, shutil
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

PORT = 8090
packages, events, modev, memories, responds, actions, decos = {}, [], [], {}, {}, {}, {}
peds = [
    ("c0", "Lucia", "player_zero", -1001, 521, 2, {"isFollower": True}),
    ("g1", "Big Mike", "s_m_x_aa_bouncerlow_00", -1003, 522, 4, {}),
    ("cop1", "Officer Diaz", "s_m_y_cop_01", -1001, 501, 20, {"isPolice": True}),
    ("cop2", "Officer Kim", "s_m_y_cop_01", -1100, 600, 120, {"isPolice": True}),
    ("e1", "Tasha", "s_f_y_bartender_01", -786, 488, 60, {"atWork": True}),
    ("p1", "Rick", "a_m_y_beach_01", -790, 480, 65, {}),
    ("cap", "Captain Reyes", "s_m_x_aa_yachtcaptainmid_00", 1505, -2601, 90, {}),
    ("x1", "Nobody", "a_m_y_beach_01", -995, 530, 12, {}),
]

class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    def log_message(self, *a): pass
    def send(self, obj, code=200):
        b = json.dumps(obj).encode()
        self.send_response(code); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        p = self.path
        if p == "/api/v1/mods": return self.send([])
        if p.startswith("/api/v1/actions/"): return self.send({"registered": p.split("/")[-1] in actions})
        if p == "/api/v1/game/state":
            return self.send({"player": {"name": "Jason"}, "snapshot": {"player": {"x": -1000, "y": 520}, "clock": {"h": 21, "m": 5, "day": 13, "mon": 11},
                              "peds": [{"id": i, "x": x, "y": y, "human": True} for i, n, m, x, y, d, e in peds]}})
        if p == "/api/v1/actors":
            return self.send([dict({"UUID": i, "name": n, "modelName": m, "distance": d}, **e) for i, n, m, x, y, d, e in peds])
        if p.startswith("/api/v1/relationships"):
            return self.send([{"with": "pc:FRIEND", "level": "close friend"}, {"with": "pc:X", "level": "met once"}])
        self.send({"error": "?"}, 404)
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0)); body = json.loads(self.rfile.read(n) or b"{}"); p = self.path
        if p == "/api/v1/packages":
            assert body["behaviour"] == "none" and body["priority"] == 1
            packages.setdefault(body["actor"], set()).add(body["packageName"])
        elif p == "/api/v1/packages/remove": packages.get(body["actor"], set()).discard(body["packageName"])
        elif p == "/api/v1/events/short-lived": events.append(body)
        elif p == "/api/v1/events/mod": modev.append(body["event_name"])
        elif p.endswith("/memories"): memories.setdefault(p.split("/")[4], []).append(body["content"])
        elif p == "/api/v1/dialogue/respond": responds.setdefault(body["npc"], []).append(body["trigger"])
        elif p == "/api/v1/actions":
            for r in body["eligibilityRules"]:
                for c in r["conditions"]: assert c["decoratorName"] == "has_package"
            actions[body["name"]] = body
        elif p == "/api/v1/decorators": decos[body["name"]] = body
        elif p == "/api/v1/decorators/get_street/call": return self.send({"value": "Ocean Drive"})
        self.send({"ok": True})

srv = ThreadingHTTPServer(("127.0.0.1", PORT), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()

WINE = sys.argv[1].endswith(".asi")
root = "/tmp/pmwin" if WINE else "/tmp/pmtest"
shutil.rmtree(root, ignore_errors=True); os.makedirs(root + "/plugins/PandaMartViceNet"); os.makedirs(root + "/data"); os.makedirs(root + "/mods")
# PandaMart v5.2.1: phonemod.log in VODKA's data folder; the plugin has to find it on its own
log = root + "/data/phonemod.log"
open(root + "/mods/pandamart.ini", "w").write("[bodyguards]\ndoorman_fee = 5000\ndoorman_wage = 250\n")
open(root + "/plugins/PandaMartViceNet/PandaMartViceNet.ini", "w").write(f"vicenet_port = {PORT}\n")
def line(msg):
    ts = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%fZ")
    return f"{ts}  INFO phonemod::shop: {msg}\n"  # phonemod.log: tracing without colours
open(log, "w").write(line("mod state: applied; the owners hold 1 lines, the same as the lines taken: l lot 50 # parking lot"))
if WINE:
    shutil.copy(sys.argv[1], root + "/plugins/PandaMartViceNet.asi")
    shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/winhost/host.exe", root + "/plugins/host.exe")
    proc = subprocess.Popen(["wine64", "host.exe"], cwd=root + "/plugins", stderr=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True, env=dict(os.environ, WINEDEBUG="-all"))
else:
    proc = subprocess.Popen([sys.argv[1], "14"], stderr=subprocess.STDOUT, stdout=subprocess.PIPE, text=True)
time.sleep(8 if WINE else 3)
with open(log, "a") as f:
    for m in ["business: bought The Vault for $750,000: cash $800,000 -> $50,000 (request state Some(5))",
              "shop house: done: Star Point House: bought for $1,650,000, mod deed 504d4805",
              "empire: Westline Warehouse is now yours, for $2,400,000. Buy supplies next: it makes bottles of cannabis vape oil while supplies last.",
              "guards: hired a doorman as guard 1 for $5,000: cash $50,000 -> $45,000",
              "cruise: bought for $15,000,000 (cash $15,100,000 -> $100,000)",
              "cruise: the player put ashore; the ship waits at (1500.0 -2600.0)",
              "cruise: the captain sails to Off the Keys by [(1, 2)]",
              "bribes: paid $40,000 to clear the road (3500 m to the marker): cash $1 -> $0",
              "bribes: 2 side roads to close: (-1000 500 4) facing 90, (-1200 650 4) facing 270",
              "bribes: the road to (-2100 900) kept clear for up to 410 s (3500 m); the wanted ceiling was 5",
              "shop pay: Pegassi Penthouse: $2,500,000 taken; now the item, the game's free way",
              "shop house: done: Pegassi Penthouse: bought for $2,500,000, 3 garages (item 1:2)",
              "bribes test: wanted level 1 -> 0 (asked 1)"]:
        f.write(line(m))
time.sleep(5)
snap = {k: sorted(v) for k, v in packages.items()}
with open(log, "a") as f:
    f.write(line("guards: guard 1 (Doorman) dismissed"))
    f.write(line("bribes: the road open again (arrived); 4 vehicles taken away; the wanted ceiling back to 5"))
time.sleep(5)
after = {k: sorted(v) for k, v in packages.items()}
out = proc.communicate()[0]
print(out[-3000:])
for k in ["c0", "g1", "cop1", "cop2", "e1", "p1", "cap", "x1"]:
    print(f"--- {k}:"); [print("   ", s) for s in snap.get(k, [])]
print("AFTER guard dismissed + road open:", {k: len(v) for k, v in after.items()})
print("actions:", sorted(actions)); print("mod events:", modev); print("memories:", json.dumps(memories, indent=1)); print("responds:", json.dumps(responds, indent=1))
print("events:", [e["description"][:100] for e in events])
fail = []
def chk(c, msg):
    if not c: fail.append(msg)
J = lambda k: " | ".join(snap.get(k, []))
chk("$" not in J("c0"), "companion context has a price")
chk("The Vault" in J("c0") and "Pegassi Penthouse" in J("c0") and "HIRED PROTECTION" in J("c0") and "not one of them" in J("c0"), "companion knows what he owns / guards")
chk("$5,000" in J("g1") and "$250 a day" in J("g1") and "Lucia" in J("g1"), "guard knows his deal and the companions")
chk("$40,000" in J("cop1") and "YOUR POST" in J("cop1") and "Ocean Drive" in J("cop1"), "closure cop")
chk("$40,000" in J("cop2"), "other cop knows the bribe")
chk("$" not in J("e1") and "BOSS" in J("e1"), "employee: boss, no price")
chk("$" not in J("cap") and "Off the Keys" in J("cap"), "captain: owner, no price")
chk("$" not in J("p1") and J("x1") == "", "customer / stranger")
chk(len(actions) == 6, "6 actions")
chk("Star Point House" in J("c0") and "Westline Warehouse" in J("c0"), "v5.2.1 home and yard purchases seen")
chk(not after.get("g1") and not after.get("cop1") and "HIRED PROTECTION" not in " ".join(after.get("c0", [])), "stale knowledge removed")
chk(any("$750,000" in e["description"] for e in events), "purchase event carries the price (the memory)")
chk("$" not in " ".join(memories.get("pc:FRIEND", ["x"])), "word of mouth without price")
chk("ERROR" not in out and "runtime error" not in out, "sanitizers clean")
print("\nFAILED: " + "; ".join(fail) if fail else "\nALL CHECKS PASSED")
