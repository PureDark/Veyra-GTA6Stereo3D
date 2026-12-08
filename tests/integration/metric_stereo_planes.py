"""Check meter-to-pixel reprojection and MoGe point recovery on the real GPU path."""
import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

import numpy as np
import onnx
from onnx import TensorProto, helper, numpy_helper


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("test_exe", type=Path)
    parser.add_argument("scratch", type=Path)
    args = parser.parse_args()
    h, w = 224, 392
    y, x = np.mgrid[:h, :w]
    z = np.where(y < h / 2, 1., np.where(y < 2*h/3, 3., 12.))
    def point_map(fov, depths):
        half = np.tan(np.deg2rad(fov/2))
        cloud = np.stack([(2*(x+0.5)/w-1)*depths*half, (2*(y+0.5)/h-1)*depths*half*360/640,
                          depths-0.7, x*0, x*0, x*0+1, x*0+1], axis=-1)
        cloud[:12, :, :3] = 500
        cloud[:12, :, 6] = 0
        return cloud

    flat = np.ones_like(z)
    args.scratch.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=args.scratch) as temp:
        fixtures = [
            (3, z, 90, "90", "bands"),
            (6, point_map(70, z), 70, "auto", "bands"),
            (6, point_map(110, z), 110, "auto", "bands"),
            # One plane is underdetermined. With fresh history use 90°, or the explicit override.
            (6, point_map(90, flat), 90, "auto", "single"),
            (6, point_map(70, flat), 70, "70", "single"),
        ]
        for index, data, fov, override, layout in fixtures:
            file, output = ("moge-2-small", "geometry") if index==6 else ("dav2-metric-indoor", "depth")
            values = data[None].astype(np.float32)
            image = helper.make_tensor_value_info("image", TensorProto.FLOAT, [1,3,h,w])
            result = helper.make_tensor_value_info(output, TensorProto.FLOAT, values.shape)
            nodes = [helper.make_node("ReduceMean", ["image"], ["mean"], keepdims=0),
                     helper.make_node("Mul", ["mean", "zero"], ["offset"]),
                     helper.make_node("Add", ["fixture", "offset"], [output])]
            graph = helper.make_graph(nodes, "known_depth_planes", [image], [result],
                                      [numpy_helper.from_array(values, "fixture"),
                                       numpy_helper.from_array(np.array(0, np.float32), "zero")])
            model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 13)], ir_version=7)
            onnx.save(model, Path(temp, file + ".onnx"))
            subprocess.run([args.test_exe.resolve(), temp, str(index), "--metric-planes", str(fov), override, layout], check=True)


if __name__ == "__main__":
    main()
