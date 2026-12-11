# Read-only snapshot of GameLoop state into this research folder.
# NOTHING outside this folder is written. The live Configs.db is opened with
# mode=ro and copied through SQLite's online backup API (consistent even while
# GameLoop holds the DB open with a 1.7 MB WAL).
import os, sqlite3, shutil, datetime

APPDATA = os.environ["APPDATA"]
HERE = os.path.dirname(os.path.abspath(__file__))
SNAP = os.path.join(HERE, "snapshot")
os.makedirs(SNAP, exist_ok=True)

src_db = os.path.join(APPDATA, r"Tencent\GameLoop\db\Configs.db")
dst_db = os.path.join(SNAP, "Configs.db")
src_smk = os.path.join(APPDATA, r"Tencent\GameLoop\config\com.activision.callofduty.shooter\smk.conf")
dst_smk = os.path.join(SNAP, "smk.conf")

# Consistent DB snapshot via the backup API, source opened READ-ONLY.
uri = "file:" + src_db.replace("\\", "/") + "?mode=ro"
src = sqlite3.connect(uri, uri=True)
dst = sqlite3.connect(dst_db)
with dst:
    src.backup(dst)
dst.close()
src.close()
print("db snapshot ok:", dst_db, os.path.getsize(dst_db), "bytes")

if os.path.exists(src_smk):
    shutil.copy2(src_smk, dst_smk)
    print("smk.conf copied:", os.path.getsize(dst_smk), "bytes")

# Engine JSON/config files (read-only copies).
GLDATA = r"D:\Program Files\Tencent\GameLoopData\app\config"
for name in ("com.tencent.androws.conf", "com.activision.callofduty.shooter.conf"):
    p = os.path.join(GLDATA, name)
    if os.path.exists(p):
        shutil.copy2(p, os.path.join(SNAP, name))
        print("copied:", name, os.path.getsize(p), "bytes")

print("snapshot taken at", datetime.datetime.now().isoformat())
