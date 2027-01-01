"""Generate the tiny ONNX models in tests/data (needs `pip install onnx numpy`).

They follow the input/output contract of the real models but contain no trained
weights: a white frame means "somebody stands in the middle", a dark grey one with a
white spot "somebody lies there", and a black one "nobody".
"""

import json
import os

import numpy as np
import onnx
from onnx import TensorProto, helper, numpy_helper

FLOAT = TensorProto.FLOAT
DATA_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")


def const(name, value):
    return numpy_helper.from_array(np.array(value), name)


def info(name, shape):
    return helper.make_tensor_value_info(name, FLOAT, shape)


def save(folder, name, nodes, inputs, outputs, constants):
    graph = helper.make_graph(nodes, name, inputs, outputs, constants)
    model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 13)])
    model.ir_version = 8  # readable by the bundled ONNX Runtime
    onnx.checker.check_model(model)
    os.makedirs(os.path.join(DATA_DIR, folder), exist_ok=True)
    onnx.save(model, os.path.join(DATA_DIR, folder, f"{name}.onnx"))


def detector(folder, fail_when_bright=False, boxes=((192, 192, 80, 180, 1),), only_corner=False):
    """Boxes (cx, cy, w, h, certainty) of a 384x384 picture, by default one.

    They are scored by the brightest pixel: 0 up to the grey of the border, 1 for white.
    With `fail_when_bright`, a white pixel produces an impossible reshape, so
    inference fails on bright frames and works again on black ones. With `only_corner`,
    only the upper left corner of the input counts.
    """
    # Like YOLOX: one row per cell, relative to the cell. These use the largest cells.
    size, cell = 512, 32
    cells = size // cell
    first = sum((size // small) ** 2 for small in (8, 16))
    rows, values = [], []
    for number, box in enumerate(boxes):
        x, y, width, height = (value * size / 384 / cell for value in box[:4])
        rows.append([0, first + number * cells])  # the first cell of a row each
        values.append([x, y - number, np.log(width), np.log(height), box[4], 1])
    indices = [[*row, value] for row in rows for value in range(6)]

    shape_nodes = [helper.make_node("Identity", ["one_by_one"], ["shape"])]
    if fail_when_bright:
        shape_nodes = [
            helper.make_node("Cast", ["peak"], ["extra"], to=TensorProto.INT64),
            helper.make_node("Add", ["one_by_one", "extra"], ["shape"]),
        ]
    save(
        folder,
        "detector",
        [
            helper.make_node("Slice", ["images", "start", "end", "sides"], ["seen"]),
            helper.make_node("ReduceMax", ["seen"], ["brightest"], keepdims=0),
            helper.make_node("Sub", ["brightest", "grey"], ["above"]),
            helper.make_node("Div", ["above", "range"], ["share"]),
            helper.make_node("Clip", ["share", "zero"], ["peak"]),
            *shape_nodes,
            helper.make_node("Reshape", ["peak", "shape"], ["score"]),
            helper.make_node("Mul", ["score", "is_class"], ["class_factor"]),
            helper.make_node("Add", ["class_factor", "is_box"], ["factor"]),
            helper.make_node("ConstantOfShape", ["output_shape"], ["nothing"]),
            helper.make_node("ScatterND", ["nothing", "indices", "values"], ["people"]),
            helper.make_node("Mul", ["people", "factor"], ["output"]),
        ],
        [info("images", [1, 3, size, size])],
        [info("output", [1, 5376, 85])],
        [
            const("start", np.int64([0, 0])),
            const("end", np.int64([16, 16] if only_corner else [size, size])),
            const("sides", np.int64([2, 3])),
            const("grey", np.float32(114)),
            const("range", np.float32(141)),
            const("zero", np.float32(0)),
            const("one_by_one", np.int64([1, 1, 1])),
            const("is_class", np.float32([[[0] * 5 + [1] * 80]])),
            const("is_box", np.float32([[[1] * 5 + [0] * 80]])),
            const("output_shape", np.int64([1, 5376, 85])),
            const("indices", np.int64(indices)),
            const("values", np.float32(values).reshape(-1)),
        ],
    )
    if not only_corner:  # which uses the built-in description
        without_turned_copy(folder)


def without_turned_copy(folder):
    """A white picture looks the same from every side and would show a second person."""
    path = os.path.join("models", "onnx", "detector.manifest.json")
    with open(os.path.join(os.path.dirname(DATA_DIR), "..", path), encoding="utf-8") as file:
        manifest = json.load(file)
    manifest["architecture"] = "stand-in for tests"
    manifest["postprocessing"]["also_turned"] = 0
    del manifest["note"]
    target = os.path.join(DATA_DIR, folder, "detector.manifest.json")
    with open(target, "w", encoding="utf-8") as file:
        json.dump(manifest, file, indent=2)
        file.write("\n")


def pose(folder, sees_black=False, fail=False):
    """A person who stands in a bright crop, lies in a grey one, and is gone in the dark.

    With `sees_black`, they also lie in the dark. With `fail`, an impossible reshape makes
    every inference fail. The size is only known while the model runs, so loading works.
    """
    # Places in 40x56, scaled to the 384 columns and 512 rows of RTMPose.
    standing = [(20, 6)] * 5 + [(13, 14), (27, 14), (11, 22), (29, 22), (10, 30), (30, 30)]
    standing += [(15, 31), (25, 31), (15, 41), (25, 41), (15, 50), (25, 50)]
    lying = [(4, 49)] * 5 + [(9, 47), (9, 51), (14, 47), (14, 51), (19, 47), (19, 51)]
    lying += [(25, 47), (25, 51), (31, 47), (31, 51), (37, 47), (37, 51)]
    # In the dark the crop follows the last pose, so this one must stay in its middle.
    dark = [(round(20 + (x - 20) * 0.75), y - 21) for x, y in lying]
    maps = {}
    for name, joints in (("standing", standing), ("lying", lying), ("dark", dark)):
        columns = np.zeros((1, 17, 384), np.float32)
        rows = np.zeros((1, 17, 512), np.float32)
        for joint, (x, y) in enumerate(joints):
            columns[0, joint, round(x * 384 / 40)] = 0.95
            rows[0, joint, round(y * 512 / 56)] = 0.95
        maps[f"{name}_x"], maps[f"{name}_y"] = columns, rows
    for axis in "xy":
        seen = maps.pop(f"dark_{axis}")
        maps[f"unseen_{axis}"] = seen if sees_black else 0 * seen

    # The average of the normalised input is about -2 for black and 2.44 for white.
    def average(brightness):
        return np.float32(brightness * 4.425 - 1.986)

    size, extra = "input", []
    failing = []
    if fail:
        size = "impossible"
        extra = [const("one", np.int64([1])), const("nothing", np.float32(0))]
        failing = [
            helper.make_node("ReduceMax", ["input"], ["most"], keepdims=0),
            helper.make_node("Mul", ["most", "nothing"], ["none"]),
            helper.make_node("Reshape", ["none", "one"], ["single"]),
            helper.make_node("Add", ["single", "two"], ["wanted"]),
            helper.make_node("Cast", ["wanted"], ["wanted_shape"], to=TensorProto.INT64),
            helper.make_node("Reshape", ["single", "wanted_shape"], ["never"]),
            helper.make_node("ReduceSum", ["never"], ["zero"], keepdims=0),
            helper.make_node("Add", ["input", "zero"], ["impossible"]),
        ]
        extra.append(const("two", np.float32([2])))
    nodes = [
        *failing,
        helper.make_node("ReduceMean", [size], ["mean"], axes=[1, 2, 3], keepdims=1),
        helper.make_node("Squeeze", ["mean", "last"], ["brightness"]),
        helper.make_node("Greater", ["brightness", "bright"], ["is_bright"]),
        helper.make_node("Greater", ["brightness", "dark"], ["is_visible"]),
    ]
    for axis in "xy":
        nodes += [
            helper.make_node(
                "Where", ["is_bright", f"standing_{axis}", f"lying_{axis}"], [f"person_{axis}"]
            ),
            helper.make_node(
                "Where", ["is_visible", f"person_{axis}", f"unseen_{axis}"], [f"simcc_{axis}"]
            ),
        ]
    save(
        folder,
        "pose",
        nodes,
        [info("input", ["n", 3, 256, 192])],
        [info("simcc_x", ["n", 17, 384]), info("simcc_y", ["n", 17, 512])],
        [
            const("last", np.int64([3])),
            const("bright", average(0.55)),
            const("dark", average(0.2)),
            *(const(name, values) for name, values in maps.items()),
            *extra,
        ],
    )


def main():
    # 100x200 in the corner of a picture that is 800 pixels on its longer side.
    detector("corner", boxes=[(24, 48, 48, 96, 1)], only_corner=True)
    detector("clean")
    pose("clean")
    # In a black picture the detector misses the person but pose still finds them.
    detector("pose_only")
    pose("pose_only", sees_black=True)
    # Two people side by side, each found twice.
    detector(
        "two_people",
        boxes=[
            (170, 192, 80, 180, 1),
            (176, 194, 80, 180, 0.8),
            (214, 192, 80, 180, 0.9),
            (208, 190, 80, 180, 0.7),
        ],
    )
    pose("two_people")
    # Loads, but the pose model never works.
    detector("failing_pose")
    pose("failing_pose", fail=True)
    # Loads, but the detector fails on bright frames.
    detector("failing_detector", fail_when_bright=True)
    pose("failing_detector")


if __name__ == "__main__":
    main()
