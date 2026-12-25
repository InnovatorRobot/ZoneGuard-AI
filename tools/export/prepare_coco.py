"""Download COCO 2017 and keep only the labels of people.

    python -m tools.export.prepare_coco             # everything, about 20 GB
    python -m tools.export.prepare_coco val2017     # only this part, 1 GB

ultralytics skips a picture as corrupt when its labels hold a class that the
dataset does not list. Almost every COCO picture of a person also shows other
labelled things, so the other labels must be removed instead of ignored.
Pictures without people stay, as examples of what is not a person.
"""

import os
import sys
import urllib.request
import zipfile

from ultralytics import settings

LABELS_URL = "https://github.com/ultralytics/assets/releases/download/v0.0.0/coco2017labels.zip"
IMAGES_URL = "https://s3.amazonaws.com/images.cocodataset.org/zips/{}.zip"
SPLITS = ("train2017", "val2017")


def download(url, folder):
    path = os.path.join(folder, os.path.basename(url))
    if not os.path.exists(path):
        print(f"Downloading {url}")
        urllib.request.urlretrieve(url, path + ".part")
        os.replace(path + ".part", path)  # a cancelled download is never reused
    return path


def only_people(labels):
    """The lines of class 0 (person) of one YOLO label file."""
    return "".join(line for line in labels.splitlines(keepends=True) if line.startswith("0 "))


def write_labels(archive, split, folder):
    people = 0
    os.makedirs(os.path.join(folder, "labels", split), exist_ok=True)
    with zipfile.ZipFile(archive) as source:
        for name in source.namelist():
            if f"/labels/{split}/" in name and name.endswith(".txt"):
                text = only_people(source.read(name).decode())
                people += bool(text)
                target = os.path.join(folder, "labels", split, os.path.basename(name))
                with open(target, "w") as f:
                    f.write(text)
    return people


def main():
    splits = sys.argv[1:] or SPLITS
    unknown = set(splits) - set(SPLITS)
    if unknown:
        sys.exit(f"Unknown part: {', '.join(sorted(unknown))}. Choose from {', '.join(SPLITS)}.")

    folder = os.path.join(settings["datasets_dir"], "coco-person")
    os.makedirs(os.path.join(folder, "images"), exist_ok=True)
    labels = download(LABELS_URL, folder)
    for split in splits:
        with zipfile.ZipFile(download(IMAGES_URL.format(split), folder)) as images:
            images.extractall(os.path.join(folder, "images"))
        people = write_labels(labels, split, folder)
        print(f"{split}: {people} pictures with people, in {folder}")


if __name__ == "__main__":
    main()
