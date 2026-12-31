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

# The SHA-256 is that of the .onnx file, before it is changed.
MODELS = {
    "detector": (
        "https://github.com/Megvii-BaseDetection/YOLOX/releases/download/0.1.1rc0/yolox_s.onnx",
        "c5c2d13e59ae883e6af3b45daea64af4833a4951c92d116ec270d9ddbe998063",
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


# --- The detector for smaller pictures ---
# The file is made for pictures of 640x640, but the model works with others too. 512x512
# needs a third less time. An ONNX file is a list of fields, each with a number and either
# a value or a length and that many bytes; only the sizes noted in it have to change.

OLD_SIZE, NEW_SIZE = 640, 512
SMALLER_DETECTOR = "9d599ee6c58c95ceb582a99d32a14608ff13d6100c778dcb5f2e23c2e3833cf2"
# Put there by earlier versions of this script, so it can be replaced.
EARLIER_MODELS = {"427cc366d34e27ff7a03e2899b5e3671425c262ea2291f88bb942bc1cc70b0f7"}


def read_number(data, at):
    value, shift = 0, 0
    while True:
        byte = data[at]
        value |= (byte & 127) << shift
        at, shift = at + 1, shift + 7
        if byte < 128:
            return value, at


def number(value):
    result = bytearray()
    while value > 127:
        result.append(value & 127 | 128)
        value >>= 7
    return bytes([*result, value])


def fields(data):
    """All (number, content) of a message. The content is bytes, or an int for a value."""
    at = 0
    while at < len(data):
        key, at = read_number(data, at)
        if key & 7 == 0:
            content, at = read_number(data, at)
        elif key & 7 == 2:
            length, at = read_number(data, at)
            content, at = data[at : at + length], at + length
        else:
            raise RuntimeError("The detector has an unexpected format.")
        yield key >> 3, content


def message(parts):
    """The opposite of `fields`."""
    return b"".join(
        number(key << 3) + number(content)
        if isinstance(content, int)
        else number(key << 3 | 2) + number(len(content)) + content
        for key, content in parts
    )


def changed(data, path, change):
    """`data` with every field at the end of `path` replaced by change(content)."""
    return message(
        (key, content)
        if key != path[0]
        else (key, change(content) if len(path) == 1 else changed(content, path[1:], change))
        for key, content in fields(data)
    )


def smaller_detector(model):
    def cells(size):
        return sum((size // cell) ** 2 for cell in (8, 16, 32))

    sizes = {OLD_SIZE: NEW_SIZE, cells(OLD_SIZE): cells(NEW_SIZE)}

    def change_graph(graph):
        # Field 13 repeats the sizes inside the model, which can be left out.
        graph = message((key, content) for key, content in fields(graph) if key != 13)
        for inputs_or_outputs in (11, 12):
            # Its type, tensor, shape, dimension and the value of that.
            path = (inputs_or_outputs, 2, 1, 2, 1, 1)
            graph = changed(graph, path, lambda size: sizes.get(size, size))
        return graph

    return changed(model, (7,), change_graph)


# Changes to a downloaded file, and the SHA-256 afterwards.
CHANGES = {"detector": (smaller_detector, SMALLER_DETECTOR)}


def install(name, folder):
    url, expected = MODELS[name]
    change, final = CHANGES.get(name, (None, expected))
    target = folder / f"{name}.onnx"
    present = sha256(target.read_bytes()) if target.exists() else None
    if present == final:
        print(f"{target}: already there")
    elif present and present not in EARLIER_MODELS:
        raise RuntimeError(f"{target} is another model. Move it away first.")
    else:
        print(f"{target}: downloading ...", flush=True)
        data = download(url)
        if sha256(data) != expected:
            raise RuntimeError(f"{url} is not the expected file. Nothing was saved.")
        if change:
            data = change(data)
            if sha256(data) != final:
                raise RuntimeError(f"{url} could not be changed as expected. Nothing was saved.")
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
