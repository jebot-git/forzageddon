#!/usr/bin/env python3
# /// script
# requires-python = ">=3.11,<3.14"
# dependencies = ["numpy==2.2.6", "fast-simplification==0.1.12", "Pillow==11.3.0"]
# ///
"""Bake two verified pixiv CC0 VRMs into the pedestrian and debris MD3s."""

import argparse
from collections import defaultdict
from functools import cached_property, lru_cache
import hashlib
from io import BytesIO
import json
from pathlib import Path
import struct
import sys
import tempfile
from urllib.request import urlopen

import fast_simplification
import numpy as np
from PIL import Image

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from generate_models import Model, md3

REVISION = "e16eb187100149a315ad92c3c9968f1d5baa6c7d"
SOURCES = {
    "marshal": (
        "HairSample_Male",
        "7aeca142dabbc26ba0f5b9c998c8f3cb6df341287d67788427ac837223785a3f",
    ),
    "spectator": (
        "HairSample_Female",
        "adfd242317aaabc773f31f7fff7b013979fbb5baa47e97427a78913d9cb4e979",
    ),
}
TRIANGLE_BUDGET = 1920
POSES = ("step_l", "step_r", "stand", "flinch", "run_l", "pass_l", "run_r", "pass_r")


def source(cache, name, digest):
    path = cache / (name + ".vrm")
    if not path.exists():
        url = f"https://raw.githubusercontent.com/madjin/vrm-samples/{REVISION}/vroid/beta/{name}.vrm"
        with urlopen(url, timeout=90) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Unexpected download digest for {name}")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Unexpected digest for {path}")
    return data


def rotation(axis, degrees):
    angle = np.deg2rad(degrees)
    c, s = np.cos(angle), np.sin(angle)
    m = np.eye(4)
    a, b = {"x": (1, 2), "y": (2, 0), "z": (0, 1)}[axis]
    m[a, a] = m[b, b] = c
    m[a, b], m[b, a] = -s, s
    return m


class Avatar:
    def __init__(self, data, name):
        if data[:4] != b"glTF":
            raise ValueError("Expected binary glTF")
        length = struct.unpack_from("<I", data, 12)[0]
        self.g = json.loads(data[20 : 20 + length])
        self.blob = data[28 + length :]
        vrm = self.g["extensions"]["VRM"]
        meta = vrm["meta"]
        if (
            meta["title"],
            meta["licenseName"],
            meta["violentUssageName"],
            meta["commercialUssageName"],
        ) != (name, "CC0", "Allow", "Allow"):
            raise ValueError(
                "VRM identity or embedded permissions differ from pinned source"
            )
        self.bones = {
            bone["node"]: bone["bone"] for bone in vrm["humanoid"]["humanBones"]
        }
        self.parent = {
            child: i
            for i, node in enumerate(self.g["nodes"])
            for child in node.get("children", [])
        }

    @lru_cache(None)
    def accessor(self, index):
        a = self.g["accessors"][index]
        view = self.g["bufferViews"][a["bufferView"]]
        dtype = np.dtype(
            {5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[a["componentType"]]
        )
        size = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        return np.ndarray(
            (a["count"], size),
            dtype,
            self.blob,
            view.get("byteOffset", 0) + a.get("byteOffset", 0),
            strides=(view.get("byteStride", size * dtype.itemsize), dtype.itemsize),
        )

    @lru_cache(None)
    def alpha(self, material):
        index = self.g["extensions"]["VRM"]["materialProperties"][material][
            "textureProperties"
        ]["_MainTex"]
        image = self.g["images"][self.g["textures"][index]["source"]]
        v = self.g["bufferViews"][image["bufferView"]]
        start = v.get("byteOffset", 0)
        with Image.open(BytesIO(self.blob[start : start + v["byteLength"]])) as tex:
            return np.array(
                tex.convert("RGBA")
                .getchannel("A")
                .resize((512, 512), Image.Resampling.BOX)
            )

    @lru_cache(None)
    def region(self, node):
        bone = self.bones.get(node)
        bases = {
            "head": "head",
            "neck": "head",
            "leftUpperArm": "larm",
            "rightUpperArm": "rarm",
            "leftUpperLeg": "lleg",
            "rightUpperLeg": "rleg",
        }
        if bone in bases:
            return bases[bone]
        return self.region(self.parent[node]) if node in self.parent else "torso"

    @lru_cache(None)
    def pose(self, index, frame):
        node = self.g["nodes"][index]
        if node.get("rotation", [0, 0, 0, 1]) != [0, 0, 0, 1] or node.get(
            "scale", [1, 1, 1]
        ) != [1, 1, 1]:
            raise ValueError(
                "Pinned skeleton is expected to have translation-only local bind transforms"
            )
        local = np.eye(4)
        local[:3, 3] = node.get("translation", [0, 0, 0])
        bone = self.bones.get(index, "")
        side = 1 if bone.startswith("left") else -1
        # In bind space the upper arms point sideways. Fold the elbows about
        # their local Y axis after lowering the shoulders, towards VRM -Z.
        if frame < 3:
            swing = side * (-1, 1, 0)[frame]
            if bone.endswith("UpperArm"):
                local = local @ rotation("x", -swing * 22) @ rotation("z", side * 71)
            elif bone.endswith("LowerArm"):
                local = local @ rotation("x", 12)
            elif bone.endswith("UpperLeg"):
                local = local @ rotation("x", swing * 23)
            elif bone.endswith("LowerLeg"):
                local = local @ rotation("x", -8 - max(0, -swing) * 17)
            elif bone.endswith("Foot"):
                local = local @ rotation("x", -swing * 9)
        elif frame == 3:
            if bone.endswith("UpperArm"):
                local = local @ rotation("x", 64) @ rotation("z", side * 62)
            elif bone.endswith("LowerArm"):
                local = local @ rotation("z", -side * 92) @ rotation("y", -side * 35)
            elif bone in ("spine", "neck"):
                local = local @ rotation("x", -12)
            elif bone.endswith("UpperLeg"):
                local = local @ rotation("x", 15)
            elif bone.endswith("LowerLeg"):
                local = local @ rotation("x", -31)
        else:
            cycle = (frame - 4 + (0 if side == 1 else 2)) % 4
            if bone in ("spine", "chest"):
                local = local @ rotation("x", -7)
            elif bone.endswith("UpperArm"):
                local = local @ rotation("x", (-49, -10, 52, 13)[cycle]) @ rotation("z", side * 70)
            elif bone.endswith("LowerArm"):
                local = local @ rotation("y", -side * (75, 65, 89, 80)[cycle])
            elif bone.endswith("UpperLeg"):
                local = local @ rotation("x", (47, 13, -32, 23)[cycle])
            elif bone.endswith("LowerLeg"):
                local = local @ rotation("x", (-28, -12, -55, -83)[cycle])
            elif bone.endswith("Foot"):
                local = local @ rotation("x", (-14, 0, 23, 8)[cycle])
        return (
            self.pose(self.parent[index], frame) @ local
            if index in self.parent
            else local
        )

    @cached_property
    def transforms(self):
        frames = []
        for frame in range(len(POSES)):
            skins = []
            for skin in self.g["skins"]:
                bind = (
                    self.accessor(skin["inverseBindMatrices"])
                    .reshape(-1, 4, 4)
                    .transpose(0, 2, 1)
                )
                skins.append(
                    np.stack([self.pose(i, frame) for i in skin["joints"]]) @ bind
                )
            frames.append(skins)
        return frames

    @lru_cache(None)
    def positions(self, skin, pos, joints, weights):
        p = self.accessor(pos)
        j = self.accessor(joints)
        w = self.accessor(weights)
        points = np.column_stack((p, np.ones(len(p))))
        result = []
        for frame in self.transforms:
            # Linear blend skinning against the source inverse bind matrices.
            weighted = np.einsum("vk,vkij,vj->vi", w, frame[skin][j], points)[:, :3]
            result.append(
                weighted * [-1, 1, -1]
            )  # VRM 0.x faces -Z, driving actors face +Z.
        return np.stack(result)


def paint(material, style, center_y):
    if "_HAIR" in material:
        return "slate" if style == "marshal" else "umber"
    if "EyeWhite" in material or "EyeHighlight" in material:
        return "ivory"
    if "EyeIris" in material:
        return "glassline" if style == "marshal" else "bronze"
    if any(part in material for part in ("Brow", "Eyeline", "Eyelash")):
        return "graphite"
    if "Mouth" in material:
        return "lips"
    if "_SKIN" in material:
        if style == "spectator" and "_Body_" in material and center_y < 0.57:
            return "tights"
        return "skin"
    if "Tops" in material:
        if style == "marshal":
            return "reflector" if 1.16 < center_y < 1.20 else "jacket"
        return "coat" if center_y > 0.87 else "denim"
    if "Bottoms" in material:
        return "denim"
    return "rubber"


def parts(avatar, style):
    # Keep whole garments together during reduction so continuous sleeves and
    # hemlines remain watertight across the later debris cuts.
    groups = defaultdict(list)
    source_count = 0
    for node in avatar.g["nodes"]:
        if "mesh" not in node:
            continue
        skin = node["skin"]
        bones = avatar.g["skins"][skin]["joints"]
        for prim in avatar.g["meshes"][node["mesh"]]["primitives"]:
            attributes = prim["attributes"]
            faces = avatar.accessor(prim["indices"]).reshape(-1, 3)
            source_count += len(faces)
            mat = avatar.g["materials"][prim["material"]]["name"]
            if "EyeExtra" in mat or "EyeHighlight" in mat or "Mouth" in mat:
                continue
            if (
                avatar.g["materials"][prim["material"]].get("alphaMode", "OPAQUE")
                != "OPAQUE"
            ):
                uv = avatar.accessor(attributes["TEXCOORD_0"])[faces].mean(axis=1)
                xy = np.clip(np.floor(uv * 512).astype(int), 0, 511)
                faces = faces[avatar.alpha(prim["material"])[xy[:, 1], xy[:, 0]] >= 96]
            rest = avatar.accessor(attributes["POSITION"])[faces].mean(axis=1)
            if "_Body_" in mat and "_SKIN" in mat:
                # The VRM retains body geometry beneath the costume for editing.
                # Remove the hidden body and feet before decimation to keep
                # independently simplified surfaces from poking through clothes.
                x, y = np.abs(rest[:, 0]), rest[:, 1]
                neck, cuff = (1.49, 0.595) if style == "marshal" else (1.36, 0.52)
                visible = ((x < 0.14) & (y > neck)) | (x > cuff)
                if style == "spectator":
                    visible |= (y > 0.13) & (y < 0.66)
                faces = faces[visible]
            if not len(faces):
                continue
            points = avatar.positions(
                skin,
                attributes["POSITION"],
                attributes["JOINTS_0"],
                attributes["WEIGHTS_0"],
            )
            joint = avatar.accessor(attributes["JOINTS_0"])
            weights = avatar.accessor(attributes["WEIGHTS_0"])
            rig_region = [avatar.region(k) for k in bones]
            regions = []
            for face in faces:
                if node["name"] != "Body":
                    regions.append("head")
                else:
                    votes = defaultdict(float)
                    for vertex in face:
                        for k, w in zip(joint[vertex], weights[vertex]):
                            if w:
                                votes[rig_region[k]] += w
                    regions.append(max(votes, key=votes.get))
            groups[mat].append((points[:, faces], regions))
    return groups, source_count


def simplify(groups):
    # Give the facial openings and thin hair locks more triangles per square
    # metre. The rest of the silhouette reads at road distance.
    sizes = {
        mat: sum(len(regions) for _, regions in blocks) ** 0.63
        for mat, blocks in groups.items()
    }
    for mat in sizes:
        if "_HAIR" in mat:
            sizes[mat] *= 1.35
        if "_Face_" in mat:
            sizes[mat] *= 1.45
    for mat, blocks in groups.items():
        source = np.concatenate([corners for corners, _ in blocks], axis=1)
        regions = np.concatenate([r for _, r in blocks])
        centers = source[2].mean(axis=1)
        corners = source.reshape(len(POSES), -1, 3)
        _, indices, faces = np.unique(
            np.round(corners[2], 6), axis=0, return_index=True, return_inverse=True
        )
        frames = corners[:, indices]
        faces = faces.reshape(-1, 3).astype(np.int32)
        target = min(
            len(faces), max(12, int(TRIANGLE_BUDGET * sizes[mat] / sum(sizes.values())))
        )
        reduced, faces = fast_simplification.simplify(
            frames[2].copy(), faces, target_count=target, agg=5
        )
        if not len(faces):
            continue

        def nearest(samples, points, count):
            # Chunk the query to bound memory when processing thousands of strands.
            for start in range(0, len(samples), 64):
                ds = ((samples[start : start + 64, None] - points[None]) ** 2).sum(
                    axis=2
                )
                ix = np.argpartition(ds, count - 1, axis=1)[:, :count]
                yield ix, np.take_along_axis(ds, ix, axis=1)

        result = []
        for neighbors, ds in nearest(reduced, frames[2], min(3, len(frames[2]))):
            weight = 1 / np.maximum(ds, 1.0e-10)
            weight /= weight.sum(axis=1, keepdims=True)
            delta = (frames - frames[2])[:, neighbors, :]
            result.append((delta * weight[None, :, :, None]).sum(axis=2))
        posed = reduced[None, :, :] + np.concatenate(result, axis=1)
        face_regions = np.concatenate(
            [
                regions[ix[:, 0]]
                for ix, _ in nearest(reduced[faces].mean(axis=1), centers, 1)
            ]
        )
        if any(
            s in mat
            for s in ("EyeIris", "EyeWhite", "FaceEyeline", "FaceBrow", "FaceEyelash")
        ):
            # Separate the VRM's coplanar eye cards from the reduced face.
            posed[:, :, 2] += 0.017 if "EyeWhite" in mat else 0.020
        yield mat, posed, faces, face_regions


def seam_points(vertices, triangles, regions, seams):
    # Shared garment edges that cross a bone-group cut bound an exposed end.
    edges = {}
    for (a, b, c), region in zip(triangles, regions):
        for i, j in ((a, b), (b, c), (c, a)):
            edge = (min(i, j), max(i, j))
            neighbor = edges.setdefault(edge, region)
            if neighbor != region:
                seam = tuple(sorted((region, neighbor)))
                seams[seam].extend(vertices[[i, j]])


def close_seams(debris, seams):
    for (left, right), points in seams.items():
        ring = np.unique(np.round(points, 5), axis=0)
        if len(ring) < 3:
            continue
        center = ring.mean(axis=0)
        _, _, axes = np.linalg.svd(ring - center, full_matrices=False)
        projected = (ring - center) @ axes[:2].T
        angle = np.arctan2(projected[:, 1], projected[:, 0])
        ring = ring[np.argsort(angle)]
        vertices = np.vstack((center, ring))
        for region in (left, right):
            model = debris[region]
            inside = np.concatenate([v for v, _ in model.parts.values()]).mean(axis=0)
            triangles = []
            for i, point in enumerate(ring):
                j = (i + 1) % len(ring)
                triangle = (0, i + 1, j + 1)
                if (
                    np.dot(np.cross(point - center, ring[j] - center), center - inside)
                    < 0
                ):
                    triangle = triangle[::-1]
                triangles.append(triangle)
            model.add("wound", vertices, triangles)


def bake(style, avatar, output):
    groups, source_count = parts(avatar, style)
    reduced = list(simplify(groups))
    if not reduced:
        raise ValueError("Avatar reduction produced no geometry")
    minimum = np.min([np.min(frames[:3, :, 1]) for _, frames, _, _ in reduced])
    maximum = np.max([np.max(frames[:3, :, 1]) for _, frames, _, _ in reduced])
    scale = (1.78 if style == "marshal" else 1.70) / (maximum - minimum)
    foot_height = np.min([np.min(frames[:, :, 1], axis=1) for _, frames, _, _ in reduced], axis=0)
    poses = [Model() for _ in POSES]
    debris = defaultdict(Model)
    seams = defaultdict(list)
    for mat, frames, tris, regions in reduced:
        colors = np.array(
            [paint(mat, style, center) for center in frames[2, tris, 1].mean(axis=1)]
        )
        if "_Body_" in mat and "_SKIN" in mat:
            # Scalp and hair cards share color so gaps between locks retain hair depth.
            scalp = (regions == "head") & (
                frames[2, tris, 1].mean(axis=1)
                > (1.577 if style == "marshal" else 1.455)
            )
            colors = colors.astype("<U16")
            colors[scalp] = "slate" if style == "marshal" else "umber"
        frames[:, :, 1] -= foot_height[:, None]
        frames *= scale
        seam_points(frames[2], tris, regions, seams)
        for color in sorted(set(colors)):
            mask = colors == color
            used, ix = np.unique(tris[mask], return_inverse=True)
            for model, vs in zip(poses, frames):
                model.add(color, vs[used], ix.reshape(-1, 3))
            for region in sorted(set(regions[mask])):
                used, ix = np.unique(
                    tris[mask & (regions == region)], return_inverse=True
                )
                debris[region].add(color, frames[2, used], ix.reshape(-1, 3))
    def cloth_uv(model):
        # Rest-pose coordinates keep the fabric fixed to animated triangles.
        # The same projection in full-body space also matches detached pieces.
        return {
            name: [(3.2 * (x + .63 * z), 3.2 * y) for x, y, z in vertices]
            for name, (vertices, _) in model.parts.items()
            if name in ("coat", "jacket", "denim")
        }

    md3(style, poses, POSES, output, cloth_uv(poses[2]))
    triangles = sum(len(t) for _, t in poses[0].parts.values())
    print(
        f"{style}: {source_count} source triangles -> {triangles} triangles x {len(POSES)} poses"
    )
    close_seams(debris, seams)
    profile = []
    for name, region in [
        ("head", "head"),
        ("torso", "torso"),
        ("arm", "larm"),
        ("right_arm", "rarm"),
        ("leg", "lleg"),
        ("right_leg", "rleg"),
    ]:
        piece = debris[region]
        vs = np.concatenate([vertices for vertices, _ in piece.parts.values()])
        center = (vs.min(axis=0) + vs.max(axis=0)) * 0.5
        extent = (vs.max(axis=0) - vs.min(axis=0)) * 0.5
        profile.append([*center, *extent])
        centered = Model()
        for color, (vertices, tris) in piece.parts.items():
            centered.add(color, np.asarray(vertices) - center, tris)
        prefix = "gib_" if style == "marshal" else "spectator_gib_"
        md3(prefix + name, [centered], ["debris"], output, cloth_uv(piece))
    return profile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--cache", type=Path, default=Path.home() / ".cache/forzageddon/pedestrians"
    )
    parser.add_argument("--output", type=Path, default=ROOT / "assets")
    parser.add_argument(
        "--profiles",
        type=Path,
        help="Physics profile include path (defaults to src/ for a repository bake).",
    )
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.output) as tmp:
        staging = Path(tmp)
        profiles = []
        for style, (name, digest) in SOURCES.items():
            profile = bake(
                style, Avatar(source(args.cache, name, digest), name), staging
            )
            profiles.append(
                "    { // "
                + style
                + "\n"
                + "".join(
                    "        {" + ", ".join(f"{n:.5f}f" for n in values) + "},\n"
                    for values in profile
                )
                + "    },\n"
            )
        physics = args.profiles
        if physics is None and args.output.resolve() == (ROOT / "assets").resolve():
            physics = ROOT / "src" / "pedestrian_shapes.inc"
        if physics:
            physics.write_text(
                "// Generated by tools/pedestrians/bake.py. Centre and half-extents in metres.\n"
                + "".join(profiles)
            )
        for product in sorted(staging.glob("*.md3")):
            product.replace(args.output / product.name)


if __name__ == "__main__":
    main()
