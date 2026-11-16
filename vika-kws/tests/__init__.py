import os
import sys

VIKA_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SRC_DIR = os.path.join(VIKA_ROOT, "src")
SCRIPTS_DIR = os.path.join(VIKA_ROOT, "scripts")

for p in [VIKA_ROOT, SRC_DIR, SCRIPTS_DIR]:
    if p not in sys.path:
        sys.path.insert(0, p)
