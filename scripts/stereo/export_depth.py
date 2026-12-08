"""Export the official stereo depth checkpoints for Veyra's GPU tensor binding."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

import torch


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("model", choices=["zipdepth", "dav2-small", "vda-small", "dav2-metric-indoor", "dav2-metric-outdoor", "vda-metric-small"])
    parser.add_argument("--repo", required=True, type=Path)
    parser.add_argument("--weights", required=True, type=Path)
    parser.add_argument("--output-dir", required=True, type=Path)
    args = parser.parse_args()
    repo = args.repo.resolve()
    weights = args.weights.resolve(strict=True)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    path = args.output_dir.resolve() / (args.model + ".onnx")
    tmp = path.with_suffix(".tmp.onnx")
    if args.model == "zipdepth":
        subprocess.run([sys.executable, str(repo / "scripts/export.py"), "--format", "onnx",
                        "--ckpt", str(weights), "--height", "224", "--width", "384",
                        "--opset", "13", "--output", str(tmp)], check=True)
    else:
        metric_dav = args.model.startswith("dav2-metric-")
        sys.path.insert(0, str(repo / "metric_depth" if metric_dav else repo))
        os.environ["XFORMERS_DISABLED"] = "1"
        video = args.model.startswith("vda-")
        options = {}
        if metric_dav:
            options["max_depth"] = 20.0 if args.model.endswith("indoor") else 80.0
        if video:
            options["metric"] = args.model == "vda-metric-small"
        if video:
            from video_depth_anything.video_depth import VideoDepthAnything as Model
        else:
            from depth_anything_v2.dpt import DepthAnythingV2 as Model
        model = Model(encoder="vits", features=64, out_channels=[48, 96, 192, 384], **options).eval()
        model.load_state_dict(torch.load(weights, weights_only=True, map_location="cpu"))

        class StereoDepth(torch.nn.Module):
            def __init__(self):
                super().__init__()
                self.net = model
                self.register_buffer("mean", torch.tensor([0.485, 0.456, 0.406]).reshape(3, 1, 1))
                self.register_buffer("std", torch.tensor([0.229, 0.224, 0.225]).reshape(3, 1, 1))

            def forward(self, image):
                prediction = self.net((image - self.mean) / self.std)
                return prediction[:, -1] if video else prediction

        shape = (1, 2, 3, 224, 392) if video else (1, 3, 224, 392)
        with torch.inference_mode():
            torch.onnx.export(StereoDepth().eval(), torch.zeros(shape), str(tmp), dynamo=False,
                              input_names=["image"], output_names=["depth"], opset_version=17)
    import onnx
    onnx.checker.check_model(str(tmp))
    tmp.replace(path)
    print(path)


if __name__ == "__main__":
    main()
