"""Export all three models.

    python -m tools.export.export_all

Each step loads its PyTorch model, writes `<name>.onnx` and
`<name>.manifest.json` into models/onnx/, and compares PyTorch with ONNX Runtime.
A failure in one step does not stop the others; a summary is printed at the end.
"""

import importlib
import sys
import traceback

STEPS = ("detector", "pose", "action")


def main():
    results = {}
    for name in STEPS:
        try:
            # Imported here, so that a missing source project only stops its own step.
            importlib.import_module(f"tools.export.export_{name}").main()
            results[name] = "ok"
        except Exception as exc:
            results[name] = f"FAILED: {exc}"
            traceback.print_exc()
            print()

    print("=" * 50)
    print("Export summary")
    print("=" * 50)
    for name, status in results.items():
        print(f"  {name:10s} {status}")
    if any(status != "ok" for status in results.values()):
        sys.exit(1)


if __name__ == "__main__":
    main()
