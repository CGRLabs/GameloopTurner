# Deeper read-only inspection of the snapshot copy.
import json, os, re, sqlite3

HERE = os.path.dirname(os.path.abspath(__file__))
SNAP = os.path.join(HERE, "snapshot")
DB = os.path.join(SNAP, "Configs.db")
SMK = os.path.join(SNAP, "smk.conf")
PKG = "com.activision.callofduty.shooter"

con = sqlite3.connect(DB)
con.row_factory = sqlite3.Row
out = []
def w(s=""): out.append(s)
def rows(sql, p=()): return con.execute(sql, p).fetchall()

w("# Deep dive: the new keymap system")
w()
w("## Full keymap_mode JSON (mode 13)")
r = rows("SELECT value0 FROM key_map_configs_cache_official WHERE key=?", (f"keymap_mode.unlogin.{PKG}.13",))
if r:
    w("```json")
    w(json.dumps(json.loads(r[0]["value0"]), indent=2))
    w("```")
w()
w("## lastmodeid / recentlyused raw")
for key in (f"lastmodeid.unlogin.{PKG}", f"recentlyused_mode.{PKG}"):
    r = rows("SELECT value0 FROM key_map_configs_cache_official WHERE key=?", (key,))
    w(f"- `{key}` = {r[0]['value0']!r}" if r else f"- `{key}` MISSING")
w()
w("## SwitchOperation rules in the USER blob (mode 13)")
r = rows("SELECT value0 FROM key_map_configs_cache_official WHERE key LIKE 'keymap_data.%'")
blob = r[0]["value0"] if r else ""
ops = re.findall(r"<SwitchOperation\b[^>]*?/?>", blob)
w(f"- total SwitchOperation tags: {len(ops)}")
tex_refs = re.findall(r'TextureId="(\d+)"', blob)
from collections import Counter
w(f"- TextureId references (top 20): {Counter(tex_refs).most_common(20)}")
w("- first 3 SwitchOperation tags:")
for o in ops[:3]:
    w("```xml")
    w(o[:600])
    w("```")
w()
w("## User blob envelope (head, scrubbed of long values)")
w("```xml")
w(blob[:800])
w("```")
w()
w("## Official blob envelope (mode 13 / sol 28)")
r = rows("SELECT value0 FROM key_map_configs_cache_official WHERE key=?", (f"offcial_keymap_data2.{PKG}.13.28",))
off = r[0]["value0"] if r else ""
w("```xml")
w(off[:800])
w("```")
w(f"- official SwitchOperation count: {off.count('SwitchOperation')}")
w()
w("## offcial_config2 jump table")
r = rows("SELECT value1 FROM key_map_configs_cache_official WHERE key=?", (f"offcial_config2.{PKG}",))
cfg = r[0]["value1"] if r else ""
switches = re.findall(r"<Switch\b[^>]*>", cfg)
mode_ids = re.findall(r'ModeID="(\d+)"', cfg)
w(f"- {len(switches)} <Switch> entries, ModeIDs referenced: {sorted(set(mode_ids))}")
w("- first 6 switches:")
for s in switches[:6]:
    w("```xml")
    w(s[:400])
    w("```")
w()
w("## key_map_aux_setting")
for r in rows("SELECT * FROM key_map_aux_setting"):
    w("- " + ", ".join(f"{k}={r[k]!r}"[:120] for k in r.keys()))
w()
w("## global_config")
for r in rows("SELECT * FROM global_config"):
    w(f"- pkg={r['pkg_name']!r} url={r['split_screen_background_url']!r}")
w()
w("## configs encrypt/json_data flags")
for r in rows("SELECT id, key, encrypt, json_data IS NOT NULL AS has_json FROM configs WHERE key LIKE ?", (f"%{PKG}%",)):
    w(f"- id={r['id']} encrypt={r['encrypt']} has_json={r['has_json']} key={r['key']}")
w()
w("## key_map_screenshot")
for r in rows("SELECT pkg_name, mode_id, solution_id, length(pic) AS pic_bytes FROM key_map_screenshot"):
    w(f"- {r['pkg_name']} mode={r['mode_id']} sol={r['solution_id']} pic={r['pic_bytes']}B")
w()
w("## sqlite_sequence")
for r in rows("SELECT * FROM sqlite_sequence"):
    w(f"- {r['name']}: {r['seq']}")
w()
w("## smk.conf Tex ids grouped")
text = open(SMK, "rb").read().decode("utf-8", "replace")
entries = re.findall(r'<Tex id="(\d+)"[^>]*?(?:comm="([^"]*)")?\s*/>', text, re.S)
ids = sorted({int(i) for i, _ in entries})
w(f"- {len(ids)} unique ids: primary={sum(1 for i in ids if i < 20000)}, 30xxx={sum(1 for i in ids if i >= 30000)}")
comm = {int(i): c for i, c in entries if c}
w("- sample comm labels: " + ", ".join(f"{k}={v}" for k, v in list(comm.items())[:10]))

report = "\n".join(out)
open(os.path.join(HERE, "deep-dive-before.md"), "w", encoding="utf-8").write(report + "\n")
print("written deep-dive-before.md")
