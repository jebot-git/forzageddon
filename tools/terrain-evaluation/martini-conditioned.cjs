// Adapt upstream RTIN refinement through its shared midpoint error field.
// The original height nodes, edge midpoints and held-out samples stay separate.
function pin(perTile, x, z) {
    perTile.errors[z * perTile.martini.gridSize + x] = Infinity;
}

function orientLastCells(mesh, source) {
    const {vertices, triangles} = mesh;
    const pending = new Map();
    for (let t = 0; t < triangles.length; t += 3) {
        const ids = triangles.subarray(t, t + 3);
        const xs = Array.from(ids, i => vertices[2 * i]);
        const zs = Array.from(ids, i => vertices[2 * i + 1]);
        const x = Math.min(...xs), z = Math.min(...zs);
        if (Math.max(...xs) !== x + 1 || Math.max(...zs) !== z + 1) continue;
        const key = 64 * z + x;
        if (!pending.has(key)) {
            pending.set(key, t);
            continue;
        }
        // Two terminal triangles of the same unit square can share either
        // diagonal without changing any edge split in neighbouring squares.
        const first = pending.get(key);
        const corners = [];
        for (const index of [first, t]) {
            for (const i of triangles.subarray(index, index + 3)) {
                corners[vertices[2 * i] - x + 2 * (vertices[2 * i + 1] - z)] = i;
            }
        }
        const [sw, se, nw, ne] = corners;
        const base = z * 65 + x, y = source.centers[key], h = source.heights;
        const ascending = Math.abs(.5 * (h[base] + h[base + 66]) - y);
        const descending = Math.abs(.5 * (h[base + 1] + h[base + 65]) - y);
        if (ascending <= descending) {
            triangles.set([sw, ne, se], first);
            triangles.set([sw, nw, ne], t);
        } else {
            triangles.set([sw, nw, se], first);
            triangles.set([se, nw, ne], t);
        }
    }
}

module.exports = function conditionedMesh(sampler, source, tolerance, interpolate) {
    const tile = sampler.createTile(Float32Array.from(source.heights));
    for (let i = 0; i <= 64; ++i) {
        pin(tile, i, 0); pin(tile, i, 64);
        pin(tile, 0, i); pin(tile, 64, i);
    }
    // A strict zero test would refine numerical noise from float game samples.
    const limit = Math.max(.00025, tolerance);
    for (;;) {
        tile.update(); // propagate forced splits to RTIN ancestors and diamonds
        const mesh = tile.getMesh(tolerance);
        orientLastCells(mesh, source);
        const nodes = interpolate(mesh, source.heights, 65, 0, 0);
        const centers = interpolate(mesh, source.heights, 64, .5, .5);
        let changed = false;
        for (let i = 0; i < nodes.length; ++i) {
            if (Math.abs(nodes[i] - source.heights[i]) <= limit || tile.errors[i] === Infinity) continue;
            tile.errors[i] = Infinity;
            changed = true;
        }
        for (let i = 0; i < centers.length; ++i) {
            if (Math.abs(centers[i] - source.centers[i]) <= limit) continue;
            const x = i % 64, z = Math.floor(i / 64);
            for (let dz = 0; dz < 2; ++dz) for (let dx = 0; dx < 2; ++dx) {
                if (tile.errors[(z + dz) * 65 + x + dx] === Infinity) continue;
                pin(tile, x + dx, z + dz);
                changed = true;
            }
        }
        if (!changed) return mesh;
    }
};
