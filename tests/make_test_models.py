"""Generate the tiny ONNX models in tests/data (needs `pip install onnx numpy`).

They follow the input/output contract of the real models but contain no trained
weights: a bright frame means "one person in the middle", a black frame means
"nobody", and the action is always "Fall Down" ("Lying Down" in `lying`).
"""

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


def detector(folder, fail_when_bright=False, boxes=((192, 192, 80, 180, 1),)):
    """Boxes (cx, cy, w, h, certainty), by default one, scored by the brightest pixel.

    With `fail_when_bright`, a white pixel produces an impossible reshape, so
    inference fails on bright frames and works again on black ones.
    """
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
            helper.make_node("ReduceMax", ["image"], ["peak"], keepdims=0),
            *shape_nodes,
            helper.make_node("Reshape", ["peak", "shape"], ["scalar"]),
            helper.make_node("Mul", ["scalar", "certainty"], ["obj"]),
            helper.make_node("Concat", ["box", "obj", "one"], ["detections"], axis=2),
        ],
        [info("image", [1, 3, 384, 384])],
        [info("detections", [1, len(boxes), 6])],
        [
            const("one_by_one", np.int64([1, 1, 1])),
            const("box", np.float32([[box[:4] for box in boxes]])),
            const("certainty", np.float32([[box[4:] for box in boxes]])),
            const("one", np.ones((1, len(boxes), 1), np.float32)),
        ],
    )


def pose(folder, bias):
    """A standing skeleton scored by mean crop brightness (about -0.45..0.55) + bias."""
    joints = [(20, 6)] * 5 + [(13, 14), (27, 14), (11, 22), (29, 22), (10, 30), (30, 30)]
    joints += [(15, 31), (25, 31), (15, 41), (25, 41), (15, 50), (25, 50)]
    indices = np.int64([[0, k, y, x] for k, (x, y) in enumerate(joints)])
    save(
        folder,
        "pose",
        [
            helper.make_node("ConstantOfShape", ["map_shape"], ["zeros"]),
            helper.make_node("ScatterND", ["zeros", "indices", "ones"], ["skeleton"]),
            helper.make_node("ReduceMean", ["crops"], ["mean"], axes=[1, 2, 3], keepdims=1),
            helper.make_node("Add", ["mean", "bias"], ["score"]),
            helper.make_node("Mul", ["score", "skeleton"], ["heatmaps"]),
        ],
        [info("crops", ["n", 3, 224, 160])],
        [info("heatmaps", ["n", 17, 56, 40])],
        [
            const("map_shape", np.int64([1, 17, 56, 40])),
            const("indices", indices),
            const("ones", np.ones(17, np.float32)),
            const("bias", np.float32(bias)),
        ],
    )


def action(folder, label=6, fail=False):
    """Always the same label, by default "Fall Down".

    With `fail`, an impossible reshape makes every inference fail. The size is only
    known while the model runs, so loading works.
    """
    result, extra = [helper.make_node("Add", ["nothing", "fall"], ["scores"])], []
    if fail:
        extra = [const("one", np.int64([1])), const("two", np.float32([2]))]
        result = [
            helper.make_node("Reshape", ["nothing", "one"], ["single"]),
            helper.make_node("Add", ["single", "two"], ["size"]),
            helper.make_node("Cast", ["size"], ["shape"], to=TensorProto.INT64),
            helper.make_node("Reshape", ["single", "shape"], ["impossible"]),
            helper.make_node("ReduceSum", ["impossible"], ["never"], keepdims=0),
            helper.make_node("Add", ["never", "fall"], ["scores"]),
        ]
    save(
        folder,
        "action",
        [
            helper.make_node("ReduceSum", ["points"], ["a"], keepdims=0),
            helper.make_node("ReduceSum", ["motion"], ["b"], keepdims=0),
            helper.make_node("Add", ["a", "b"], ["sum"]),
            helper.make_node("Mul", ["sum", "zero"], ["nothing"]),
            *result,
        ],
        [info("points", [1, 3, 30, 14]), info("motion", [1, 2, 29, 14])],
        [info("scores", [1, 7])],
        [
            const("zero", np.float32(0)),
            const("fall", np.float32([[0.9 if i == label else 0 for i in range(7)]])),
            *extra,
        ],
    )


def action_probe():
    """Scores the largest scaled coordinate and, as "Fall Down", the largest movement."""
    save(
        "action_probe",
        "action",
        [
            helper.make_node("Split", ["points", "parts"], ["xy", "certainty"], axis=1),
            helper.make_node("ReduceMax", ["xy"], ["reach"], keepdims=0),
            helper.make_node("ReduceMax", ["motion"], ["speed"], keepdims=0),
            helper.make_node("Mul", ["reach", "first"], ["a"]),
            helper.make_node("Mul", ["speed", "last"], ["b"]),
            helper.make_node("Add", ["a", "b"], ["scores"]),
        ],
        [info("points", [1, 3, 30, 14]), info("motion", [1, 2, 29, 14])],
        [info("scores", [1, 7])],
        [
            const("parts", np.int64([2, 1])),
            const("first", np.float32([[1, 0, 0, 0, 0, 0, 0]])),
            const("last", np.float32([[0, 0, 0, 0, 0, 0, 1]])),
        ],
    )


def main():
    action_probe()
    # Pose finds nothing on an empty frame.
    detector("clean")
    pose("clean", 0.40)
    action("clean")
    # The person lies down without falling.
    detector("lying")
    pose("lying", 0.40)
    action("lying", label=3)
    # On a dark frame the detector misses the person but pose still finds them.
    detector("pose_only")
    pose("pose_only", 0.95)
    action("pose_only")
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
    pose("two_people", 0.40)
    action("two_people")
    # Loads, but the action model rejects every input.
    detector("failing_action")
    pose("failing_action", 0.40)
    action("failing_action", fail=True)
    # Loads, but the detector fails on bright frames.
    detector("failing_detector", fail_when_bright=True)
    pose("failing_detector", 0.40)
    action("failing_detector")


if __name__ == "__main__":
    main()
