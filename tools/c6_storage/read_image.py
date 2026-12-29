# What is in a littlefs image, as JSON: every file with its SHA-256, the bytes
# in use and the size. Run in the build container by rake c6:storage, with the
# build's own littlefs-python (the host has none).
#   python read_image.py IMAGE NAME_MAX
import hashlib
import json
import sys

from littlefs import LittleFS

BLOCK = 4096
data = open(sys.argv[1], "rb").read()
fs = LittleFS(block_size=BLOCK, block_count=len(data) // BLOCK,
              name_max=int(sys.argv[2]), mount=False)
fs.context.buffer = bytearray(data)
fs.mount()
files = {}
for root, _, names in fs.walk("/"):
    for name in names:
        path = root.rstrip("/") + "/" + name
        with fs.open(path, "rb") as f:
            files[path.lstrip("/")] = hashlib.sha256(f.read()).hexdigest()
json.dump({"files": files, "used": fs.used_block_count * BLOCK, "size": len(data)}, sys.stdout)
