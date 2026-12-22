#!/usr/bin/env python3
"""Translates the shaders of the OpenGL renderer (linux/src/shaders.h) into the Metal shading language.

    macos/tools/translate_shaders.py            writes macos/PsiView/Renderer/Shaders.msl
    macos/tools/translate_shaders.py --check    fails if that file is older than the shaders

Both applications draw with the same shaders: they are written once, in GLSL, compiled to SPIR-V by glslang and written as
Metal source by SPIRV-Cross (Ubuntu: apt install glslang-tools spirv-cross; macOS: brew install glslang spirv-cross). The
application compiles the result when it starts, so that building it does not need Xcode's separate Metal toolchain.

What changes on the way: uniforms outside of blocks move into the block Values (buffer 1; Scene is buffer 0), samplers get
their numbers in the order of their declaration, and the pictures are upside down as in OpenGL (row 0 at the bottom), so
that every formula stays as it is.
"""
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHADERS = ROOT / "linux/src/shaders.h"
RENDERER = ROOT / "linux/src/gl_renderer.cpp"
OUTPUT = ROOT / "macos/PsiView/Renderer/Shaders.msl"
UNUSED = {"soften", "spread", "glass"}   # the panes of glass: on macOS the system draws them


def pieces():
    text = SHADERS.read_text(encoding="utf-8")
    return dict(re.findall(r'inline constexpr const char\* (\w+) = R"glsl\((.*?)\)glsl";', text, re.S))


def programs():
    """[(name, [vertex pieces], [fragment pieces])] as in the table of the OpenGL renderer."""
    text = RENDERER.read_text(encoding="utf-8")
    table = re.findall(r'\{"([\w ]+)", \{\{([\w, ]+)\}, \{([\w, ]+)\}\}\}', text)
    if len(table) < 10:
        sys.exit("the table of programs in gl_renderer.cpp was not understood")
    return [(name.replace(" ", "_"), v.split(", "), f.split(", ")) for name, v, f in table if name not in UNUSED]


def source_hash():
    lines = [SHADERS.read_text(encoding="utf-8"), Path(__file__).read_text(encoding="utf-8")] + [repr(p) for p in programs()]
    return hashlib.sha256("\n".join(lines).encode()).hexdigest()


def vulkan(source, stage, places):
    """GLSL 3.30 for OpenGL as GLSL 4.50 for Vulkan. `places`: the varyings and their locations, filled by the vertex stage."""
    out, values, samplers, at = [], [], [], None
    for line in source.split("\n"):
        varying = re.match(r"(flat )?(in|out) (\w+) (\w+);", line)
        uniform = re.match(r"uniform (\w+) (\w+(?:\[\d+\])?);", line)
        if varying:
            flat, way, kind, name = varying.groups()
            if way == "out":
                places[name] = len(places)
            elif name not in places:
                sys.exit(f"{name}: the vertex shader has no such output")
            line = f"layout(location = {places[name]}) {flat or ''}{way} {kind} {name};"
        elif uniform and uniform.group(1) == "sampler2D":
            line = f"layout(set = 1, binding = {len(samplers)}) uniform sampler2D {uniform.group(2)};"
            samplers.append(uniform.group(2))
        elif uniform:
            if at is None:
                at = len(out)
                out.append("")
            values.append(f"    {uniform.group(1)} {uniform.group(2)};")
            continue
        out.append(line)
    if values:
        out[at] = "layout(std140, set = 0, binding = 1) uniform Values {\n" + "\n".join(values) + "\n};"
    text = "\n".join(out)
    text, n = re.subn(r"layout\(std140\) uniform Scene", "layout(std140, set = 0, binding = 0) uniform Scene", text)
    if n != 1:
        sys.exit("the block Scene was not found")
    return "#version 450\n#define ZERO_TO_ONE\n#define gl_VertexID gl_VertexIndex\n" + text, values, samplers


def run(*command):
    done = subprocess.run([str(c) for c in command], capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"{command[0]}:\n{done.stdout}{done.stderr}")


def translate():
    parts, result = pieces(), []
    with tempfile.TemporaryDirectory() as folder:
        for name, vertex, fragment in programs():
            places = {}
            for stage, suffix, names in (("vert", "vertex", vertex), ("frag", "fragment", fragment)):
                source, values, samplers = vulkan("".join(parts[n] for n in names), stage, places)
                glsl, spirv, metal = (Path(folder) / f"{name}.{stage}{e}" for e in ("", ".spv", ".msl"))
                glsl.write_text(source, encoding="utf-8")
                run("glslangValidator", "-V", "-S", stage, "-o", spirv, glsl)
                run("spirv-cross", spirv, "--msl", "--msl-version", "20300", "--msl-decoration-binding",
                    *(["--flip-vert-y"] if stage == "vert" else []),
                    "--rename-entry-point", "main", f"{name}_{suffix}", stage, "--output", metal)
                notes = [f"//   values: {', '.join(v.strip().rstrip(';') for v in values)}"] if values else []
                notes += [f"//   textures: {', '.join(f'{k} {s}' for k, s in enumerate(samplers))}"] if samplers else []
                text = metal.read_text(encoding="utf-8").strip()
                result.append("\n".join([f"//// {name}_{suffix}"] + notes + [text]) + "\n")
    head = ("// The shaders of ΨView for Metal, translated from linux/src/shaders.h by macos/tools/translate_shaders.py.\n"
            "// Do not edit: change the original and run the script again. Every part below is a library of its own.\n"
            f"// source {source_hash()}\n\n")
    OUTPUT.write_text(head + "\n".join(result), encoding="utf-8")
    print(f"{OUTPUT.relative_to(ROOT)}: {len(result)} shaders")


if __name__ == "__main__":
    if "--check" in sys.argv:
        if not OUTPUT.exists() or f"// source {source_hash()}\n" not in OUTPUT.read_text(encoding="utf-8"):
            sys.exit("the Metal shaders are older than the GLSL ones: run macos/tools/translate_shaders.py")
        print("the Metal shaders are up to date")
    else:
        translate()
