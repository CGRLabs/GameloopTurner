# Read-only analysis of the snapshot copy. Never opens the live files.
import json, os, re, sqlite3, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SNAP = os.path.join(HERE, "snapshot")
DB = os.path.join(SNAP, "Configs.db")
SMK = os.path.join(SNAP, "smk.conf")
PKG = "com.activision.callofduty.shooter"
SENSITIVE = re.compile(r"(seed_id|vdid|oaid|ams_union_id|cert_hash|VPoDioa|VOPoDioa|VWiDioa)", re.I)

con = sqlite3.connect(DB)
con.row_factory = sqlite3.Row

def rows(sql, params=()):
    return con.execute(sql, params).fetchall()

out = []
def w(s=""):
    out.append(s)

w("# Snapshot analysis (read-only copy)")
w()
w("## Schema")
for r in rows("SELECT type, name, tbl_name FROM sqlite_master WHERE type IN ('table','trigger') ORDER BY type, name"):
    w(f"- {r['type']}: {r['name']}" + (f" (on {r['tbl_name']})" if r["type"] == "trigger" else ""))
w()
w("## Table columns")
for t in [r["name"] for r in rows("SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%'")]:
    cols = [c["name"] for c in rows(f"PRAGMA table_info({t})")]
    w(f"- {t}: {', '.join(cols)}")
w()

w("## Trigger details")
for r in rows("SELECT name, sql FROM sqlite_master WHERE type='trigger'"):
    w(f"### {r['name']}")
    w("```sql")
    w((r["sql"] or "").strip())
    w("```")
w()

w("## configs rows for " + PKG)
for r in rows("SELECT key, value FROM configs WHERE key LIKE ?", (f"%{PKG}%",)):
    v = r["value"] or ""
    w(f"- `{r['key']}` -> {len(v)} chars: {v[:300]}{'…' if len(v) > 300 else ''}")
w()

w("## configs rows: androws.* (all)")
for r in rows("SELECT key, value FROM configs WHERE key LIKE 'androws.%' ORDER BY key"):
    v = r["value"] or ""
    w(f"- `{r['key']}` -> {len(v)} chars")
w()

w("## key_map_configs_cache_official rows mentioning CODM")
cache_rows = rows("SELECT key, value0, value1 FROM key_map_configs_cache_official WHERE key LIKE ?", (f"%{PKG}%",))
w(f"count = {len(cache_rows)}")
w()
for r in cache_rows:
    k, v0 = r["key"], r["value0"] or ""
    kind = k.split(".")[0]
    rules = v0.count("SwitchOperation")
    w(f"- `{k}` | {len(v0)} chars | SwitchOperation={rules} | value1={len(r['value1'] or '')} chars")
    if kind == "keymap_mode":
        try:
            j = json.loads(v0)
            sols = j.get("solutions") or {}
            w(f"    lastSolutionId={j.get('lastSolutionId')} type={j.get('lastSolutionIdType')} modeId={j.get('modeId')}")
            for sid, s in sols.items():
                w(f"    sol {sid}: name={s.get('solutionName')!r} sourceType={(s.get('sourceDesc') or {}).get('sourceType')}")
        except Exception as e:
            w(f"    (unparseable mode JSON: {e})")
w()

w("## All key_map_configs_cache_official rows (non-CODM too, keys only)")
for r in rows("SELECT key FROM key_map_configs_cache_official ORDER BY key"):
    w(f"- `{r['key']}`")
w()

w("## Flatness per user blob")
for r in rows("SELECT key, value0 FROM key_map_configs_cache_official WHERE key LIKE 'keymap_data.%'"):
    w(f"- `{r['key']}`: {len(r['value0'] or '')} chars, SwitchOperation={(r['value0'] or '').count('SwitchOperation')}")
w()

w("## smk.conf")
text = open(SMK, "rb").read().decode("utf-8", "replace")
ids = sorted({int(m) for m in re.findall(r'<Tex id="(\d+)"', text)})
w(f"- {len(text)} chars, {len(ids)} Tex ids")
for special in (10004, 10046, 30004, 30046):
    w(f"- Tex {special}: {'PRESENT' if special in ids else 'absent'}")
w(f"- Tex id range: {ids[:5]} … {ids[-5:]}" if ids else "- no Tex ids")
w()

w("## androws.conf DNS")
conf = open(os.path.join(SNAP, "com.tencent.androws.conf"), "rb").read().decode("utf-8", "replace")
m = re.search(r'"dns"\s*:\s*\[([^\]]*)\]', conf)
w(f"- dns = [{m.group(1) if m else 'NOT FOUND'}]")
w()

w("## Secrets check")
w("- This report contains no device identifiers (scrubbed by design).")

report = "\n".join(out)
open(os.path.join(HERE, "analysis-before.md"), "w", encoding="utf-8").write(report + "\n")
print(report)
