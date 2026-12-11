"""Bake the posed CC0 Jack Russell and its rally helmet to XR64 MD3."""
import argparse
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from generate_models import Model, md3

COLORS = ((225, 222, 209), (26, 22, 23), (223, 214, 191), (155, 91, 56))


def set_position(rig, name, xyz):
    bone = rig.pose.bones[name]
    world = bone.matrix.copy()
    world.translation = Vector(xyz)
    bone.matrix = world
    bpy.context.view_layer.update()


def dog_mesh():
    rig = bpy.data.objects["Dog RIG"]
    dog = bpy.data.objects["Dog"]
    # lower the hips and tuck in the rear feet while the front feet stay on
    # the cushion. Retain the source rig's neck line and face pose.
    set_position(rig, "sacrum", (0, 1.10, -2.91))
    set_position(rig, "back-IK", (0, -.88, -.86))
    for side, sign in (("L", 1), ("R", -1)):
        set_position(rig, f"front Leg IK.{side}", (sign * .48, -1.72, -3.30))
        set_position(rig, f"back IK.{side}", (sign * .49, .04, -3.31))

    head = rig.pose.bones["Head"].head.copy()
    evaluated = dog.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = bpy.data.meshes.new_from_object(evaluated)
    mesh.transform(rig.matrix_world.inverted() @ evaluated.matrix_world)
    baked = bpy.data.objects.new("Rally dog posed", mesh)
    bpy.context.scene.collection.objects.link(baked)
    reduction = baked.modifiers.new("Triangle budget", "DECIMATE")
    reduction.ratio = .40
    bpy.context.view_layer.update()
    reduced = baked.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    reduced.calc_loop_triangles()
    vertices, triangles, colors = [], [], []
    indexed = {}
    muzzle = min(vertex.co.y for vertex in reduced.vertices)
    for tri in reduced.loop_triangles:
        ids = []
        for v in tri.vertices:
            point = reduced.vertices[v].co
            color = (34, 29, 27) if point.y < muzzle + .098 else COLORS[tri.material_index]
            key = v, color
            if key not in indexed:
                indexed[key] = len(vertices)
                vertices.append(point.copy())
                colors.append(color)
            ids.append(indexed[key])
        triangles.append(tuple(ids))
    return vertices, triangles, colors, head


def helmet(vertices, triangles, colors, head):
    # Build an open-face shell with a higher brow around the muzzle. Both
    # sides retain a cheek pad and the cut rim has a separate dark binding.
    fur = BVHTree.FromPolygons(vertices, triangles, all_triangles=True)
    center = head + Vector((-.04, -.125, .285))
    steps = 16
    base = len(vertices)
    outer_rows = 5
    radii = Vector((.615, .61, .458))
    for row in range(outer_rows + 1):
        for i in range(steps):
            azimuth = 2 * math.pi * i / steps
            forward = math.cos(azimuth)
            rim = -.52 + .46 * (1 + forward)
            # The last row is inset to give the open helmet a visible rim.
            latitude = rim if row == outer_rows else rim + (1.39 - rim) * row / (outer_rows - 1)
            rim_scale = .91 if row == outer_rows else 1
            shape = Vector((math.sin(azimuth) * math.cos(latitude), -forward * math.cos(latitude),
                            math.sin(latitude)))
            point = Vector(tuple(a * b * rim_scale for a, b in zip(shape, radii)))
            paint = (49, 48, 47) if row == outer_rows else (240, 228, 185) if abs(shape.x) < .20 else (232, 83, 38)
            vertices.append(center + point)
            colors.append(paint)
    pole = len(vertices)
    vertices.append(center + Vector((0, 0, radii.z)))
    colors.append((240, 228, 185))
    for row in range(outer_rows - 1):
        for i in range(steps):
            a = base + row * steps + i
            b = base + row * steps + (i + 1) % steps
            triangles.extend(((a, b, b + steps), (a, b + steps, a + steps)))
    for i in range(steps):
        j = (i + 1) % steps
        a, b = base + i, base + j
        triangles.extend(((b, a, a + outer_rows * steps), (b, a + outer_rows * steps, b + outer_rows * steps),
                          (base + (outer_rows - 1) * steps + i, base + (outer_rows - 1) * steps + j, pole)))

    # Follow the outside of the baked neck from one helmet rim to the other.
    # Casting both edges of the strap keeps the ribbon above the actual fur.
    strap_color = (43, 42, 39)
    strap = []

    def stitch(points):
        start = len(vertices)
        vertices.extend(points)
        colors.extend([strap_color]*2)
        if strap:
            a = strap[-1]
            triangles.extend(((a, a + 1, start + 1), (a, start + 1, start)))
        strap.append(start)

    def anchor(index, sign):
        rim = vertices[base + index]
        stitch([rim + Vector((sign * .012, width, -.009)) for width in (-.039, .039)])

    anchor(3 * steps // 4, -1)
    sections = 18
    sweep = math.pi + 1.04
    for i in range(sections + 1):
        angle = -.52 + sweep * i / sections
        outward = Vector((-math.cos(angle), 0, -math.sin(angle)))
        axis = head + Vector((-.04, -.125 - .178 * max(0, math.sin(angle)), -.065))
        points = []
        for width in (-.039, .039):
            start = axis + outward * 2 + Vector((0, width, 0))
            hit, _, _, _ = fur.ray_cast(start, -outward)
            if hit is None:
                raise ValueError(f'Helmet strap misses the neck at section {i}')
            points.append(hit + outward * .029)
        stitch(points)
    anchor(steps // 4, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[2] / "assets")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    vertices, triangles, colors, head = dog_mesh()
    helmet(vertices, triangles, colors, head)
    lo = [min(v[i] for v in vertices) for i in range(3)]
    hi = [max(v[i] for v in vertices) for i in range(3)]
    center_x = (lo[0] + hi[0]) * .5
    center_y = (lo[1] + hi[1]) * .5
    scale = .465 / (hi[2] - lo[2])
    positions = [((x - center_x) * scale, (z - lo[2]) * scale, (center_y - y) * scale) for x, y, z in vertices]
    if len(triangles) > 1400 or not (.10 < (hi[0] - lo[0]) * scale < .30 and
                                     .25 < (hi[1] - lo[1]) * scale < .60):
        raise ValueError(f"Unexpected rally dog dimensions or triangle count: {len(triangles)}, {lo}, {hi}")
    model = Model()
    model.add("bakedfinish", positions, triangles)
    model.colors["bakedfinish"] = colors
    args.output.mkdir(parents=True, exist_ok=True)
    md3("rally_dog", [model], ["seated"], args.output)
    print(f"Rally dog: {len(triangles)} triangles, {len(positions)} vertices, {hi}, {lo}")


if __name__ == "__main__":
    main()
