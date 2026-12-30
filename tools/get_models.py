"""Download the person detector and the pose model: python3 tools/get_models.py

Needs nothing but Python. The files go to the models folder of the installed app;
name another folder to use that instead:

    python3 tools/get_models.py models/onnx

YOLOX comes from https://github.com/Megvii-BaseDetection/YOLOX and RTMPose from
https://github.com/open-mmlab/mmpose. THIRD_PARTY.md says what is known about their
licences.
"""

import argparse
import hashlib
import io
import os
import shutil
import sys
import urllib.request
import zipfile
from pathlib import Path

MANIFESTS = Path(__file__).resolve().parent.parent / "models" / "onnx"
DATA_HOME = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share")

# The SHA-256 is that of the .onnx file.
MODELS = {
    "detector": (
        "https://github.com/Megvii-BaseDetection/YOLOX/releases/download/0.1.1rc0/yolox_tiny.onnx",
        "427cc366d34e27ff7a03e2899b5e3671425c262ea2291f88bb942bc1cc70b0f7",
    ),
    "pose": (
        "https://download.openmmlab.com/mmpose/v1/projects/rtmposev1/onnx_sdk/"
        "rtmpose-s_simcc-body7_pt-body7_420e-256x192-acd4a1ef_20230504.zip",
        "9aeb635b83f86aea45cf45d85798f7eba1a162de8e0d721c44e54fe5eebaf47d",
    ),
}


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def download(url):
    with urllib.request.urlopen(url, timeout=60) as answer:
        data = answer.read()
    if not url.endswith(".zip"):
        return data
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        [name] = [name for name in archive.namelist() if name.endswith(".onnx")]
        return archive.read(name)


def install(name, folder):
    url, expected = MODELS[name]
    target = folder / f"{name}.onnx"
    if target.exists() and sha256(target.read_bytes()) == expected:
        print(f"{target}: already there")
    elif target.exists():
        raise RuntimeError(f"{target} is another model. Move it away first.")
    else:
        print(f"{target}: downloading ...", flush=True)
        data = download(url)
        if sha256(data) != expected:
            raise RuntimeError(f"{url} is not the expected file. Nothing was saved.")
        partial = target.with_suffix(".part")
        partial.write_bytes(data)
        partial.replace(target)
    manifest = MANIFESTS / f"{name}.manifest.json"
    if manifest.parent != folder.resolve():
        shutil.copyfile(manifest, folder / manifest.name)


def main():
    parser = argparse.ArgumentParser(description="Download the models of ZoneGuard.")
    parser.add_argument(
        "folder", nargs="?", type=Path, default=DATA_HOME / "ZoneGuard-AI" / "models"
    )
    folder = parser.parse_args().folder
    folder.mkdir(parents=True, exist_ok=True)
    for name in MODELS:
        install(name, folder)
    print("Done. Open ZoneGuard again to use them.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError, zipfile.BadZipFile) as error:
        sys.exit(f"Not finished: {error}")
