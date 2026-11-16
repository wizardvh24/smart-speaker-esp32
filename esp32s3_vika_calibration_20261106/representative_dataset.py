from pathlib import Path
import numpy as np

def representative(root=None):
    root=Path(root) if root else Path(__file__).resolve().parent
    files=[root/'representative'/'boundary.npz']+sorted((root/'representative').glob('[0-9]*.npz'))
    for path in files:
        with np.load(path,allow_pickle=False) as data:
            yield {name:data[name].astype(np.float32) for name in data.files}
