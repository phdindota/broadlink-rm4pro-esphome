#!/usr/bin/env python3
"""Host-side tests for components/rm4_rf (no ESPHome needed): g++ + python3.

1. build_config() must reproduce the radio configs captured from the stock firmware byte-for-byte
   (16 TX frequencies, 5 RX/learn frequencies incl. channel index).
2. parse_broadlink() must decode real codes: HA "b2" packet, an RM4-learned "b1" packet.
"""
import base64, json, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
def build(name):
    exe = os.path.join(HERE, name)
    subprocess.check_call(["g++", "-std=c++17", "-O1", "-Wall", "-o", exe, os.path.join(HERE, name + ".cpp")])
    return exe
fx = json.load(open(os.path.join(HERE, "stock_configs.json")))
args = []
for f in fx["tx"]: args += ["T", f]
for f in fx["rx"]: args += ["R", f]
out = subprocess.run([build("config_test")] + args, capture_output=True, text=True, check=True).stdout.split()
fail = 0
for i in range(0, len(out), 4):
    mode, f, ch, cfg = out[i:i + 4]
    want = fx["tx"][f] if mode == "T" else fx["rx"][f]["config"]
    ok = cfg == want and (mode == "T" or int(ch) == fx["rx"][f]["channel"])
    fail += not ok
    print(("ok  " if ok else "FAIL"), mode, f, "MHz", "channel", ch)
HA_B2 = "sgU0AAsgIAsLICALIAsLICALCyALIAsgIAsgCyALIAsLIAsgIAsLIAsgIAsLICALIAsLIAsAAUoNBQAAAAAAAA=="
LEARNED_B1 = "b1c0f401009f0600220a0c210b22220b210b0c220a220c210a220c210c210c220b00015a0c210d1f0c21230a0c210d1f0c210d20220c0b21210c0b21220c0b210c21220a220c0b210c210b210c220b210c220b210c00015b0c200c210c21220b0c200c210c210c21220b0c20220b0b22220b0b210c21220b220b0c210c200c210c210c210c200c210b00015b0c210c210c21230a0b210c220b210c2222090c22220a0c22220a0b220b22220b210c0b210b220b220b220c200b220c210b00015a0d210c200d20220b0c210c210c210c20220b0b22220b0b21220b0b220c21220a220c0a220c210b220c200c210c210c210c00015a0c220b210d20210b0d210b210d200b21230b0b22220b0a22220a0c220c20210c220b0b220c200c210c200c220c200c220b00015b0b200d210c21220b0b220c200c210c21230a0c21220a0c21230a0c220a21220c210b0c220b200d210b210c220b210c210b00015b0c210c200c21230a0c210c200c220c20230b0a21230b0b21230b0b210b22220b220b0b210b220b220b220b220c200b220c00015a0c210c210c21210b0c210c210c220b21210c0b21230b0b21220a0c220b21220c220a0b220b210c220b210c210c200c220b00015b0b210d210b20230b0b210d210b210d20220b0c21220b0c21210b0c210b22220b210b0c220a220c210b210c210c210c210c0005dc"
res = subprocess.run([build("parse_test"), base64.b64decode(HA_B2).hex(), LEARNED_B1], capture_output=True, text=True, check=True).stdout
print(res, end="")
lines = res.strip().split("\n")
fail += "5a3c96" not in lines[0] or "rep 5" not in lines[0]
fail += lines[1].count("10a980") != 9 or "f 433.920" not in lines[1]
print("FAILED:", fail) if fail else print("all tests passed")
sys.exit(1 if fail else 0)
