"""Blender-side reader for the CC0 Street Racing Car mesh and corner UVs."""
import bpy
import json
import sys
from pathlib import Path

source, output = sys.argv[-2:]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=source)
body = bpy.data.objects['CarBody']
mesh = body.data
mesh.calc_loop_triangles()
coords = [body.matrix_world @ v.co for v in mesh.vertices]
uv = mesh.uv_layers.active.data
triangles = []
for face in mesh.loop_triangles:
    corners = []
    # Swapping the Blender vertical and fore/aft axes reverses winding.
    for loop in reversed(face.loops):
        x, y, z = coords[mesh.loops[loop].vertex_index]
        corners.append([x*1.22, (z+.486)*1.30, (y-.115)*1.177,
                        uv[loop].uv.x, uv[loop].uv.y])
    triangles.append(corners)
Path(output).write_text(json.dumps(triangles,separators=(',',':')))
