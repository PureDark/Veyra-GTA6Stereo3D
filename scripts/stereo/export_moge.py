"""Specialize the official MoGe-2 ViT-S normal ONNX graph for Windows ML."""
import argparse
from pathlib import Path

import numpy as np
import onnx
from onnx import TensorProto, helper, numpy_helper
from onnxsim import simplify


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("weights", type=Path)
    parser.add_argument("output_dir", type=Path)
    args = parser.parse_args()
    model = onnx.load(args.weights)
    graph = model.graph
    image, tokens = graph.input
    assert image.name == "image" and tokens.name == "num_tokens"
    for dim, value in zip(image.type.tensor_type.shape.dim, (1, 3, 224, 392)):
        dim.dim_value = value
    graph.initializer.append(numpy_helper.from_array(np.array(448, dtype=np.int64), tokens.name))
    graph.input.remove(tokens)
    # Apply the learned metric scale to all axes. The GPU recovers the remaining
    # camera-axis translation from the point map, validity mask and game FOV.
    graph.initializer.append(numpy_helper.from_array(np.array([3], dtype=np.int64), "mask_axis"))
    graph.node.extend([
        helper.make_node("Mul", ["points", "scale"], ["metric_points"]),
        helper.make_node("Unsqueeze", ["mask", "mask_axis"], ["validity"]),
        helper.make_node("Concat", ["metric_points", "normal", "validity"], ["geometry"], axis=3),
    ])
    del graph.output[:]
    graph.output.append(helper.make_tensor_value_info("geometry", TensorProto.FLOAT, [1, 224, 392, 7]))
    model, ok = simplify(model)
    if not ok:
        raise RuntimeError("MoGe specialization failed")
    onnx.checker.check_model(model)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    path = args.output_dir / "moge-2-small.onnx"
    temp = path.with_suffix(".tmp.onnx")
    onnx.save(model, temp)
    temp.replace(path)


if __name__ == "__main__":
    main()
