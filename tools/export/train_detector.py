"""Fine-tune YOLO11n as an angle-robust person detector.

Run `python -m tools.export.prepare_coco` first.
"""

from ultralytics import YOLO

from tools.export import config


def main():
    cfg = config.DETECTOR
    model = YOLO(cfg["base_weights"])  # pretrained; already strong on 'person'

    model.train(
        data=cfg["dataset"],
        imgsz=cfg["input_size"],
        epochs=80,
        batch=64,
        degrees=35,  # rotation aug -> robust to tilted/fallen people
        flipud=0.5,
        fliplr=0.5,
        scale=0.5,
        perspective=0.0005,
        mosaic=1.0,
        close_mosaic=10,
        project=config.RUNS_DIR,
        name=config.RUN_NAME,
    )


if __name__ == "__main__":
    main()
