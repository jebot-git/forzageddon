"""Bake the service canopy and race flag from Kenney's Racing Kit 1.2 OBJ archive."""
import argparse
from pathlib import Path
from zipfile import ZipFile


def read_mesh(archive, name, scale, center):
    positions, uv, vertices, faces = [], [], {}, []
    material = ""
    for line in archive.read(f"Models/OBJ format/{name}.obj").decode().splitlines():
        fields = line.split()
        if not fields:
            continue
        if fields[0] == "v":
            positions.append([float(v) for v in fields[1:4]])
        elif fields[0] == "vt":
            uv.append([float(v) for v in fields[1:3]])
        elif fields[0] == "usemtl":
            material = fields[1]
        elif fields[0] == "f":
            face = []
            for corner in fields[1:]:
                v, t, _ = map(int, corner.split("/"))
                x, y, z = positions[v - 1]
                u, w = uv[t - 1] if material == "checkers" else (0, 0)
                data = ((x - center[0]) * scale, y * scale, (z - center[1]) * scale,
                        u, w, {"_defaultMat": 0, "grey": 0, "red": 1, "checkers": 2}[material])
                face.append(vertices.setdefault(data, len(vertices)))
            for i in range(2, len(face)):
                faces.append((face[0], face[i - 1], face[i]))
    yield f"constexpr PropVertex {name}Vertices[] = {{"
    for *values, mat in vertices:
        yield "    {" + ",".join(f"{n:.5f}f" for n in values) + f",{mat}" + "},"
    yield "};"
    yield f"constexpr unsigned char {name}Triangles[][3] = {{"
    for tri in faces:
        yield "    {" + ",".join(map(str, tri)) + "},"
    yield "};"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    with ZipFile(args.archive) as source:
        rows = ["// Kenney Racing Kit 1.2 (CC0), baked with tools/import_racing_props.py."]
        rows.extend(read_mesh(source, "tent", .8, (-5, 5)))
        rows.extend(read_mesh(source, "flagCheckers", .54, (0, 0)))
    (Path(__file__).resolve().parents[1] / "src/racing_props.inc").write_text("\n".join(rows) + "\n")
