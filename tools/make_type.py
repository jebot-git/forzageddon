"""Rebuild dashboard glyph meshes using fontTools and Shapely 2.1+."""
from io import BytesIO
from pathlib import Path
import math
import struct
from urllib.request import urlopen

from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont
from shapely import constrained_delaunay_triangles
from shapely.geometry import Polygon

ROOT = Path(__file__).resolve().parents[1] / "assets/type"
SOURCE = "https://raw.githubusercontent.com/google/fonts/main/ofl/barlowcondensed/"


class Contours(BasePen):
    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.rings = []

    def _moveTo(self, point):
        self.path = [point]

    def _lineTo(self, point):
        self.path.append(point)

    def _qCurveToOne(self, control, end):
        start = self.path[-1]
        steps = max(2, math.ceil((math.dist(start, control) + math.dist(control, end)) / 65))
        for i in range(1, steps + 1):
            t = i / steps
            self.path.append(tuple((1-t)**2*a + 2*t*(1-t)*b + t*t*c
                                   for a, b, c in zip(start, control, end)))

    def _closePath(self):
        self.rings.append(Polygon(self.path))


for weight, name in [("SemiBold", "instrument"), ("ExtraBoldItalic", "display")]:
    font = TTFont(BytesIO(urlopen(SOURCE + f"BarlowCondensed-{weight}.ttf").read()))
    glyphs = font.getGlyphSet()
    with (ROOT / f"{name}.fzm").open("wb") as out:
        out.write(b"FZT1")
        for code in range(32, 127):
            glyph = glyphs[font.getBestCmap()[code]]
            pen = Contours(glyphs)
            glyph.draw(pen)
            shape = Polygon()
            for ring in pen.rings:
                shape = shape.symmetric_difference(ring)
            vertices = [p for tri in constrained_delaunay_triangles(shape).geoms
                        for p in list(tri.exterior.coords)[:3]]
            out.write(struct.pack("<HH", round(glyph.width), len(vertices)))
            for x, y in vertices:
                out.write(struct.pack("<hh", round(x), round(y)))
