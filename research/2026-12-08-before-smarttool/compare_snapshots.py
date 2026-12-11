# Diff two snapshots taken with take_snapshot.py.
#   python compare_snapshots.py <before-dir> <after-dir>
# Read-only: it only opens the copied Configs.db files.
import hashlib, json, os, re, sqlite3, sys

PKG = "com.activision.callofduty.shooter"

def sha(s):
    return hashlib.sha256(s.encode("utf-8", "replace")).hexdigest()[:16]

def load_db(path):
    con = sqlite3.connect(path)
    con.row_factory = sqlite3.Row
    cache, configs = {}, {}
    if con.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name='key_map_configs_cache_official'").fetchone():
        for r in con.execute("SELECT key, value0, value1 FROM key_map_configs_cache_official"):
            v0 = r["value0"] or ""
            cache[r["key"]] = (v0, r["value1"] or "", v0.count("SwitchOperation"))
    if con.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name='configs'").fetchone():
        for r in con.execute("SELECT key, value FROM configs"):
            configs[r["key"]] = r["value"] or ""
    con.close()
    return cache, configs

def load_smk(path):
    if not os.path.exists(path):
        return None
    text = open(path, "rb").read().decode("utf-8", "replace")
    return text, sorted({int(m) for m in re.findall(r'<Tex id="(\d+)"', text)})

def main(before, after):
    out = []
    def w(s=""): out.append(s)

    b_db = os.path.join(before, "snapshot", "Configs.db")
    a_db = os.path.join(after, "snapshot", "Configs.db")
    b_cache, b_cfg = load_db(b_db)
    a_cache, a_cfg = load_db(a_db)

    w("# Snapshot diff")
    w()
    w("## key_map_configs_cache_official")
    for label, b, a in (("ADDED  ", None, a_cache), ("REMOVED", b_cache, None)):
        for k in (a_cache if b is None else b_cache):
            if (b is None and k not in b_cache) or (a is None and k not in a_cache):
                w(f"- {label}: `{k}`")
    for k in sorted(set(b_cache) & set(a_cache)):
        bv, av = b_cache[k], a_cache[k]
        if bv == av:
            continue
        w(f"- CHANGED: `{k}`")
        w(f"    before: {len(bv[0])} chars, SwitchOperation={bv[2]}, value1={len(bv[1])}")
        w(f"    after : {len(av[0])} chars, SwitchOperation={av[2]}, value1={len(av[1])}")
        if bv[0] != av[0]:
            w(f"    value0 sha {sha(bv[0])} -> {sha(av[0])}")
    w()

    w("## configs")
    for k in sorted(set(b_cfg) | set(a_cfg)):
        bv, av = b_cfg.get(k), a_cfg.get(k)
        if bv == av:
            continue
        if bv is None:
            w(f"- ADDED: `{k}` ({len(av)} chars)")
        elif av is None:
            w(f"- REMOVED: `{k}`")
        else:
            w(f"- CHANGED: `{k}` ({len(bv)} -> {len(av)} chars)")
            # show changed JSON fields when both parse
            try:
                bj, aj = json.loads(bv), json.loads(av)
                if isinstance(bj, dict) and isinstance(aj, dict):
                    for f in sorted(set(bj) | set(aj)):
                        if bj.get(f) != aj.get(f):
                            w(f"    {f}: {str(bj.get(f))[:120]} -> {str(aj.get(f))[:120]}")
                else:
                    w(f"    before: {bv[:200]!r}")
                    w(f"    after : {av[:200]!r}")
            except Exception:
                w(f"    before: {bv[:200]!r}")
                w(f"    after : {av[:200]!r}")
    w()

    w("## smk.conf")
    bs = load_smk(os.path.join(before, "snapshot", "smk.conf"))
    as_ = load_smk(os.path.join(after, "snapshot", "smk.conf"))
    if bs and as_:
        b_ids, a_ids = set(bs[1]), set(as_[1])
        w(f"- before: {len(bs[0])} chars, {len(b_ids)} Tex ids")
        w(f"- after : {len(as_[0])} chars, {len(a_ids)} Tex ids")
        for i in sorted(a_ids - b_ids): w(f"- Tex ADDED: {i}")
        for i in sorted(b_ids - a_ids): w(f"- Tex REMOVED: {i}")
    else:
        w("- smk.conf missing in one of the snapshots")
    w()

    w("## registry export files (line-level)")
    regdir_b = os.path.join(before, "registry")
    regdir_a = os.path.join(after, "registry")
    for name in sorted(set(os.listdir(regdir_b)) & set(os.listdir(regdir_a))):
        b = open(os.path.join(regdir_b, name), encoding="utf-16", errors="replace").read().splitlines()
        a = open(os.path.join(regdir_a, name), encoding="utf-16", errors="replace").read().splitlines()
        b_set, a_set = set(b), set(a)
        added = [l for l in a if l not in b_set]
        removed = [l for l in b if l not in a_set]
        if added or removed:
            w(f"### {name}")
            for l in removed: w(f"- removed: `{l[:160]}`")
            for l in added:  w(f"- added  : `{l[:160]}`")

    text = "\n".join(out)
    dest = os.path.join(after, "diff-vs-before.md")
    open(dest, "w", encoding="utf-8").write(text + "\n")
    print(text)
    print("\nwritten:", dest)

if __name__ == "__main__":
    if len(sys.argv) != 3:
        print(__doc__ or "usage: compare_snapshots.py <before-dir> <after-dir>")
        sys.exit(2)
    main(sys.argv[1], sys.argv[2])
