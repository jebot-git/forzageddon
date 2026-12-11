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
            # Keep the unposed T-pose alongside the animated samples. It separates
            # limbs that touch in the standing and walking poses.
            bind = avatar.accessor(attributes["POSITION"]) * [-1, 1, -1]
            groups[mat].append((np.concatenate((points, bind[None]))[:, faces], regions))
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
        corners = source.reshape(len(POSES) + 1, -1, 3)
        motion = np.moveaxis(corners, 0, 1).reshape(corners.shape[1], -1)
        _, indices, faces = np.unique(
            np.round(motion, 6), axis=0, return_index=True, return_inverse=True
        )
        frames = corners[:, indices]
        source_faces = faces.reshape(-1, 3).astype(np.int32)
        target = min(len(source_faces), max(12, int(TRIANGLE_BUDGET * sizes[mat] / sum(sizes.values()))))
        pose = 3 if "Tops" in mat else 4
        bind = (.52*frames[-1] + .48*frames[pose]).astype(np.float32)
        _, _, collapses = fast_simplification.simplify(
            bind.copy(), source_faces, target_count=target, agg=5, return_collapses=True
        )
        reduced, faces, mapping = fast_simplification.replay_simplification(bind, source_faces, collapses)
        if not len(faces):
            continue

        # Transfer each reduced vertex from the closest point on an original
        # triangle incident to its own edge-collapse cluster. This interpolation
        # stays on the same anatomical surface in all eight poses.
        adjacent = [[] for _ in reduced]
        source_region = {}
        for fi, vertices in enumerate(mapping[source_faces]):
            for vertex in set(vertices):
                adjacent[vertex].append(fi)
            if len(set(vertices)) == 3:
                source_region[tuple(sorted(vertices))] = regions[fi]
        posed = np.empty((len(POSES), len(reduced), 3))
        def sample(q,neighbors):
            triangles = source_faces[neighbors]
            a, b, c = np.moveaxis(bind[triangles].astype(float), 1, 0)
            ab, ac, aq = b-a, c-a, q-a
            dot = lambda u, v: np.einsum("ij,ij->i", u, v)
            aa, bb, cc = dot(ab, ab), dot(ab, ac), dot(ac, ac)
            det = aa*cc-bb*bb
            denom = np.maximum(det, 1e-22)
            u = (cc*dot(ab, aq)-bb*dot(ac, aq))/denom
            v = (aa*dot(ac, aq)-bb*dot(ab, aq))/denom
            weights = [np.column_stack((1-u-v, u, v))]
            ds = [np.where((det>1e-22)&(u>=0)&(v>=0)&(u+v<=1),
                           dot(a+u[:,None]*ab+v[:,None]*ac-q,a+u[:,None]*ab+v[:,None]*ac-q), np.inf)]
            for k, (p, edge) in enumerate(((a,ab), (b,c-b), (c,a-c))):
                t = np.clip(dot(q-p, edge)/np.maximum(dot(edge,edge), 1e-22), 0, 1)
                w = np.zeros((len(triangles),3))
                w[:,k], w[:,(k+1)%3] = 1-t, t
                weights.append(w)
                error = p+t[:,None]*edge-q
                ds.append(dot(error,error))
            which, face = np.unravel_index(np.argmin(ds),(4,len(triangles)))
            return (frames[:-1,triangles[face]]*weights[which][face,:,None]).sum(axis=1)
        for vertex, neighbors in enumerate(adjacent):
            posed[:,vertex] = sample(reduced[vertex],neighbors)
        face_regions = np.array([source_region[tuple(sorted(tri))] for tri in faces])

        # Refine long-moving folds through the original skin. Splitting the
        # shared edge in every incident triangle keeps the garment sewn shut.
        edges = np.unique(np.sort(faces[:,[0,1,1,2,2,0]].reshape(-1,2),axis=1),axis=0)
        lengths = np.linalg.norm(posed[:,edges[:,1]]-posed[:,edges[:,0]],axis=2)
        split = {}
        added = []
        for a,b in edges[np.max(lengths-lengths[2],axis=0)>.080]:
            samples = sorted(set(adjacent[a]) | set(adjacent[b]))
            split[a,b] = posed.shape[1]+len(added)
            added.append(sample(.5*(reduced[a]+reduced[b]),samples))
        if added:
            posed = np.concatenate((posed,np.stack(added,axis=1)),axis=1)
            finer,labels = [],[]
            for tri,label in zip(faces,face_regions):
                pieces = [tuple(tri)]
                for a,b in zip(tri,np.roll(tri,-1)):
                    mid = split.get(tuple(sorted((a,b))))
                    if mid is None:
                        continue
                    for k,face in enumerate(pieces):
                        if a in face and b in face:
                            c = next(v for v in face if v!=a and v!=b)
                            pieces[k] = (a,mid,c)
                            pieces.append((mid,b,c))
                            break
                finer.extend(pieces)
                labels.extend([label]*len(pieces))
            faces,face_regions = np.array(finer),np.array(labels)
        if any(
            s in mat
            for s in ("EyeIris", "EyeWhite", "FaceEyeline", "FaceBrow", "FaceEyelash")
        ):
            # Separate the VRM's coplanar eye cards from the reduced face.
            posed[:, :, 2] += 0.017 if "EyeWhite" in mat else 0.020
        yield mat, posed, faces, face_regions


def clean_faces(frames, tris, regions, seen):
    """Weld equal trajectories and discard faces that collapse at MD3 precision."""
    grid = np.rint(frames*2048).astype(np.int32)
    trajectory = grid.transpose(1,0,2).reshape(grid.shape[1], -1)
    _, keep, remap = np.unique(trajectory, axis=0, return_index=True, return_inverse=True)
    grid = grid[:,keep]
    tris = remap[tris]
    a,b,c = np.moveaxis(grid[:,tris].astype(np.int64),2,0)
    good = np.all(np.any(np.cross(b-a,c-a),axis=2),axis=0)
    # Back-to-back hair cards and alpha-masked facial details can leave
    # identical triangles after reduction. XR64 already renders these two-sided.
    keys = [row.tobytes() for row in trajectory[keep]]
    for i,tri in enumerate(tris):
        if good[i]:
            key = tuple(sorted(keys[v] for v in tri))
            good[i] = key not in seen
            seen.add(key)
    return grid/2048, tris[good], regions[good]


def seam_points(vertices, triangles, regions, seams):
    edges = {}
    for tri, region in zip(triangles, regions):
        for i,j in zip(tri, np.roll(tri,-1)):
            a,b = tuple(vertices[i]),tuple(vertices[j])
            edge = tuple(sorted((a,b)))
            neighbor = edges.setdefault(edge,region)
            if neighbor != region:
                seams[tuple(sorted((neighbor,region)))].add(edge)


def close_seams(debris, seams):
    # A garment may have several cuts between the same two body regions, such
    # as a cuff and its liner. Cap each connected ring using its real cut edges.
    for regions, edges in seams.items():
        neighbors = defaultdict(set)
        for a,b in edges:
            neighbors[a].add(b)
            neighbors[b].add(a)
        while neighbors:
            pending = [next(iter(neighbors))]
            component = set()
            while pending:
                point = pending.pop()
                if point in neighbors:
                    component.update(tuple(sorted((point,q))) for q in neighbors[point])
                    pending.extend(neighbors.pop(point))
            rim = sorted({point for edge in component for point in edge})
            if len(rim)<3:
                continue
            center = np.rint(np.mean(rim,axis=0)*2048)/2048
            vertices = np.vstack((center,rim))
            indices = {p:i+1 for i,p in enumerate(rim)}
            for region in regions:
                model = debris[region]
                inside = np.concatenate([v for v,_ in model.parts.values()]).mean(axis=0)
                faces = []
                for p,q in sorted(component):
                    n = np.cross(p-center,q-center)
                    if np.dot(n,n)<1e-16:
                        continue
                    face = (0,indices[p],indices[q])
                    faces.append(face if np.dot(n,center-inside)>=0 else face[::-1])
                if faces:
                    used,remap=np.unique(faces,return_inverse=True)
                    model.add("wound",vertices[used],remap.reshape(-1,3))


def collision_table(style, poses):
    # Share vertices with identical motion across material seams. Store the MD3
    # grid exactly so the collision skin never drifts from its rendered pose.
    triangles, trajectories = [], []
    for material, (vertices, faces) in poses[0].parts.items():
        offset = len(trajectories)
        trajectories.extend(np.rint(np.stack([pose.parts[material][0] for pose in poses], axis=1)*2048).astype(np.int16))
        triangles.extend(np.asarray(faces)+offset)
    raw = np.array(trajectories)
    unique, mapping = np.unique(raw.reshape(len(raw),-1),axis=0,return_inverse=True)
    points = unique.reshape(-1,len(poses),3)
    triangles = mapping[np.array(triangles)]
    groups = []
    def partition(faces):
        if len(faces)<=24:
            groups.append(faces)
            return
        centers = points[faces,2].mean(axis=1)
        axis = np.argmax(np.ptp(centers,axis=0))
        order = np.argsort(centers[:,axis],kind="stable")
        middle = len(faces)//2
        partition(faces[order[:middle]])
        partition(faces[order[middle:]])
    partition(triangles)
    def row(values):
        return "{"+",".join(str(v) for v in values)+"}"
    vertices = ["{"+",".join(row(v) for v in poses)+"}" for poses in points]
    faces = [row(face) for group in groups for face in group]
    blocks = []
    offset = 0
    for group in groups:
        v = points[np.unique(group)]
        bounds = [row([*lo,*hi]) for lo,hi in zip(v.min(axis=0),v.max(axis=0))]
        blocks.append("{"+str(offset)+","+str(len(group))+",{"+",".join(bounds)+"}}")
        offset += len(group)
    return (f"constexpr int16_t {style}Vertices[][8][3] = {{\n"+",\n".join(vertices)+"\n};\n"+
            f"constexpr uint16_t {style}Faces[][3] = {{\n"+",\n".join(faces)+"\n};\n"+
            f"constexpr Block {style}Blocks[] = {{\n"+",\n".join(blocks)+"\n};\n")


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
    seams = defaultdict(set)
    seen = set()
    for mat, frames, tris, regions in reduced:
        # A long jacket hem is attached at the torso even where the garment's
        # animation follows a thigh. Keep the spectator's skirt on its waistband.
        if "Tops" in mat or (style=="spectator" and "Bottoms" in mat):
            regions = np.where(np.isin(regions, ("lleg","rleg")), "torso", regions)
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
        frames,tris,selection = clean_faces(frames,tris,np.arange(len(tris)),seen)
        regions,colors = regions[selection],colors[selection]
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
    # The source skin under the spectator's skirt was intentionally removed.
    # Its upper thigh therefore has a pre-existing open ring with no triangle
    # on the torso to register as a newly cut seam.
    for region in ("lleg","rleg"):
        piece = debris[region]
        if "wound" in piece.parts:
            continue
        edges = defaultdict(int)
        for vertices,faces in piece.parts.values():
            for tri in faces:
                for a,b in zip(tri,np.roll(tri,-1)):
                    edges[tuple(sorted((tuple(vertices[a]),tuple(vertices[b]))))]+=1
        highest = max(p[1] for edge in edges for p in edge)
        rim = {edge for edge,n in edges.items() if n==1 and min(p[1] for p in edge)>highest-.09}
        close_seams(debris,{(region,):rim})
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
        center = np.rint((vs.min(axis=0) + vs.max(axis=0)) * 1024)/2048
        extent = (vs.max(axis=0) - vs.min(axis=0)) * 0.5
        profile.append([*center, *extent])
        centered = Model()
        for color, (vertices, tris) in piece.parts.items():
            centered.add(color, np.asarray(vertices) - center, tris)
        prefix = "gib_" if style == "marshal" else "spectator_gib_"
        md3(prefix + name, [centered], ["debris"], output, cloth_uv(piece))
    return profile,collision_table(style,poses)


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
    parser.add_argument("--contact-mesh",type=Path,help="Generated posed contact mesh include.")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.output) as tmp:
        staging = Path(tmp)
        profiles,contact = [],[]
        for style, (name, digest) in SOURCES.items():
            profile,geometry = bake(
                style, Avatar(source(args.cache, name, digest), name), staging
            )
            contact.append(geometry)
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
        destination = args.contact_mesh
        if destination is None and args.output.resolve() == (ROOT/"assets").resolve():
            destination = ROOT/"src"/"pedestrian_contact.inc"
        if destination:
            destination.write_text("// Generated by tools/pedestrians/bake.py. Quantized metres × 2048.\n"+"".join(contact))
        for product in sorted(staging.glob("*.md3")):
            product.replace(args.output / product.name)


if __name__ == "__main__":
    main()
