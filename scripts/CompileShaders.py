#!/usr/bin/env python3
"""Compile GLSL 450 shaders in shaders/ to SPIR-V, MSL, and HLSL (plus DXIL/DXBC if available)."""

import argparse
import os
import pathlib
import shutil
import subprocess
import sys


STAGE_MAP = {".vert": "vert", ".frag": "frag"}
HLSL_PROFILE = {".vert": "vs_6_0", ".frag": "ps_6_0"}
FXC_PROFILE = {".vert": "vs_5_1", ".frag": "ps_5_1"}


def run(cmd: list[str]) -> None:
    proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if proc.returncode != 0:
        sys.stderr.write(f"Command failed: {' '.join(cmd)}\n{proc.stdout}\n{proc.stderr}\n")
        sys.exit(proc.returncode)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--src", default="shaders", help="Input GLSL 450 shader directory")
    parser.add_argument("--out", default="data/shaders", help="Output data shader directory")
    args = parser.parse_args()

    src_dir = pathlib.Path(args.src)
    out_dir = pathlib.Path(args.out)
    spv_dir = out_dir / "spirv"
    msl_dir = out_dir / "msl"
    hlsl_dir = out_dir / "hlsl"
    dxil_dir = out_dir / "dxil"
    dxbc_dir = out_dir / "dxbc"

    glslang = shutil.which("glslangValidator")
    glslc = shutil.which("glslc")
    spirv_cross = shutil.which("spirv-cross")
    dxc = shutil.which("dxc")
    fxc = shutil.which("fxc")

    shader_files = sorted(
        p for p in src_dir.iterdir() if p.is_file() and p.suffix in STAGE_MAP
    )
    if not shader_files:
        print(f"No shaders found in {src_dir}")
        return 1

    if glslang or glslc:
        spv_dir.mkdir(parents=True, exist_ok=True)
    if spirv_cross:
        msl_dir.mkdir(parents=True, exist_ok=True)
        hlsl_dir.mkdir(parents=True, exist_ok=True)
    if dxc:
        dxil_dir.mkdir(parents=True, exist_ok=True)
    elif fxc:
        dxbc_dir.mkdir(parents=True, exist_ok=True)

    for src in shader_files:
        stage = STAGE_MAP[src.suffix]
        spv_path = spv_dir / f"{src.name}.spv"
        msl_path = msl_dir / f"{src.name}.msl"
        hlsl_path = hlsl_dir / f"{src.name}.hlsl"
        dxil_path = dxil_dir / f"{src.name}.dxil"
        dxbc_path = dxbc_dir / f"{src.name}.dxbc"

        if glslang:
            run([glslang, "-V", "-S", stage, str(src), "-o", str(spv_path)])
        elif glslc:
            run([glslc, f"-fshader-stage={stage}", "--target-env=vulkan1.0", str(src), "-o", str(spv_path)])

        if spirv_cross and spv_path.exists():
            run([
                spirv_cross, str(spv_path),
                "--msl", "--msl-version", "20100",
                "--output", str(msl_path),
            ])
            run([
                spirv_cross, str(spv_path),
                "--hlsl", "--shader-model", "51",
                "--output", str(hlsl_path),
            ])

        if dxc and hlsl_path.exists():
            run([
                dxc, "-T", HLSL_PROFILE[src.suffix], "-E", "main",
                "-Fo", str(dxil_path), str(hlsl_path),
            ])
        elif fxc and hlsl_path.exists():
            run([
                fxc, "/T", FXC_PROFILE[src.suffix], "/E", "main",
                "/Fo", str(dxbc_path), str(hlsl_path),
            ])

    print(f"Compiled {len(shader_files)} shaders cleanly to {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
