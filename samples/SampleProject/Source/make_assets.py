"""Writes the SampleProject's source assets (models, textures, a sky) from code, so they carry no third-party
licence. Run it from anywhere with Python 3 and Pillow:  python make_assets.py
The .meta files next to the assets (their GUIDs) are made by the editor and are kept in Git; running this
again only rewrites the source files, which then re-import with the same GUIDs."""
import json
import math
import os
import struct
import zlib
from io import BytesIO

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "..", "Assets")


def path(*parts):
    p = os.path.join(ASSETS, *parts)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    return p


# ---------------------------------------------------------------------------------------------------------
# Meshes: lists of (position, normal, uv) and triangle indices, counter-clockwise from outside.

def box(sx, sy, sz, cy=0.0):
    faces = [
        ((0, 0, 1), (1, 0, 0), (0, 1, 0)),
        ((0, 0, -1), (-1, 0, 0), (0, 1, 0)),
        ((1, 0, 0), (0, 0, -1), (0, 1, 0)),
        ((-1, 0, 0), (0, 0, 1), (0, 1, 0)),
        ((0, 1, 0), (1, 0, 0), (0, 0, -1)),
        ((0, -1, 0), (1, 0, 0), (0, 0, 1)),
    ]
    verts, idx = [], []
    for n, u, v in faces:
        base = len(verts)
        for (a, b) in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            p = [n[i] * 0.5 + u[i] * 0.5 * a + v[i] * 0.5 * b for i in range(3)]
            p = (p[0] * sx, p[1] * sy + cy, p[2] * sz)
            verts.append((p, n, ((a + 1) / 2, 1 - (b + 1) / 2)))
        idx += [base, base + 1, base + 2, base, base + 2, base + 3]
    return verts, idx


def cylinder(radius, height, segments, y0=0.0, top_radius=None, caps=True):
    top_radius = radius if top_radius is None else top_radius
    verts, idx = [], []
    slope = (radius - top_radius) / height
    for i in range(segments + 1):
        a = 2 * math.pi * i / segments
        c, s = math.cos(a), math.sin(a)
        n = (c, slope, -s)
        ln = math.sqrt(sum(x * x for x in n))
        n = tuple(x / ln for x in n)
        verts.append(((c * radius, y0, -s * radius), n, (i / segments, 1.0)))
        verts.append(((c * top_radius, y0 + height, -s * top_radius), n, (i / segments, 0.0)))
    for i in range(segments):
        b = i * 2
        idx += [b, b + 2, b + 3, b, b + 3, b + 1]
    if caps:
        for (y, r, ny) in ((y0, radius, -1.0), (y0 + height, top_radius, 1.0)):
            if r <= 0:
                continue
            centre = len(verts)
            verts.append(((0, y, 0), (0, ny, 0), (0.5, 0.5)))
            for i in range(segments + 1):
                a = 2 * math.pi * i / segments
                verts.append(((math.cos(a) * r, y, -math.sin(a) * r), (0, ny, 0),
                              (0.5 + 0.5 * math.cos(a), 0.5 - 0.5 * math.sin(a))))
            for i in range(segments):
                a, b = centre + 1 + i, centre + 2 + i
                idx += [centre, a, b] if ny > 0 else [centre, b, a]
    return verts, idx


def transform(mesh, offset=(0, 0, 0), yaw=0.0):
    verts, idx = mesh
    c, s = math.cos(yaw), math.sin(yaw)

    def rot(v):
        return (v[0] * c + v[2] * s, v[1], -v[0] * s + v[2] * c)

    out = []
    for p, n, uv in verts:
        q = rot(p)
        out.append(((q[0] + offset[0], q[1] + offset[1], q[2] + offset[2]), rot(n), uv))
    return out, idx


def merge(*meshes):
    verts, idx = [], []
    for v, i in meshes:
        base = len(verts)
        verts += v
        idx += [base + x for x in i]
    return verts, idx


# ---------------------------------------------------------------------------------------------------------
# glTF

class Gltf:
    def __init__(self):
        self.bin = bytearray()
        self.doc = {"asset": {"version": "2.0", "generator": "AetherEngine make_assets.py"}, "buffers": [],
                    "bufferViews": [], "accessors": [], "meshes": [], "materials": [], "nodes": [],
                    "scenes": [{"nodes": []}], "scene": 0}

    def _view(self, data, target=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        view = {"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)}
        if target:
            view["target"] = target
        self.bin += data
        self.doc["bufferViews"].append(view)
        return len(self.doc["bufferViews"]) - 1

    def _accessor(self, view, ctype, count, kind, mn=None, mx=None):
        acc = {"bufferView": view, "componentType": ctype, "count": count, "type": kind}
        if mn is not None:
            acc["min"], acc["max"] = mn, mx
        self.doc["accessors"].append(acc)
        return len(self.doc["accessors"]) - 1

    def material(self, name, color, metallic=0.0, roughness=0.6, texture=None):
        m = {"name": name, "pbrMetallicRoughness": {"baseColorFactor": list(color), "metallicFactor": metallic,
                                                     "roughnessFactor": roughness}}
        if texture is not None:
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": texture}
        self.doc["materials"].append(m)
        return len(self.doc["materials"]) - 1

    def embedded_texture(self, png_bytes):
        view = self._view(png_bytes)
        self.doc.setdefault("images", []).append({"bufferView": view, "mimeType": "image/png"})
        self.doc.setdefault("textures", []).append({"source": len(self.doc["images"]) - 1})
        return len(self.doc["textures"]) - 1

    def mesh(self, name, primitives):
        prims = []
        for (verts, idx), material in primitives:
            pos = b"".join(struct.pack("<3f", *p) for p, _, _ in verts)
            nrm = b"".join(struct.pack("<3f", *n) for _, n, _ in verts)
            uv = b"".join(struct.pack("<2f", *t) for _, _, t in verts)
            ind = b"".join(struct.pack("<H", i) for i in idx)
            mn = [min(p[i] for p, _, _ in verts) for i in range(3)]
            mx = [max(p[i] for p, _, _ in verts) for i in range(3)]
            a_pos = self._accessor(self._view(pos, 34962), 5126, len(verts), "VEC3", mn, mx)
            a_nrm = self._accessor(self._view(nrm, 34962), 5126, len(verts), "VEC3")
            a_uv = self._accessor(self._view(uv, 34962), 5126, len(verts), "VEC2")
            a_ind = self._accessor(self._view(ind, 34963), 5123, len(idx), "SCALAR")
            prims.append({"attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv}, "indices": a_ind,
                          "material": material})
        self.doc["meshes"].append({"name": name, "primitives": prims})
        return len(self.doc["meshes"]) - 1

    def node(self, name, mesh=None, translation=None, rotation=None, children=None, root=True):
        n = {"name": name}
        if mesh is not None:
            n["mesh"] = mesh
        if translation:
            n["translation"] = list(translation)
        if rotation:
            n["rotation"] = list(rotation)
        if children:
            n["children"] = children
        self.doc["nodes"].append(n)
        index = len(self.doc["nodes"]) - 1
        if root:
            self.doc["scenes"][0]["nodes"].append(index)
        return index

    def write_gltf(self, gltf_path, bin_name):
        self.doc["buffers"] = [{"uri": bin_name, "byteLength": len(self.bin)}]
        with open(os.path.join(os.path.dirname(gltf_path), bin_name), "wb") as f:
            f.write(self.bin)
        with open(gltf_path, "w") as f:
            json.dump(self.doc, f, indent=1)

    def write_glb(self, glb_path):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.doc["buffers"] = [{"byteLength": len(self.bin)}]
        js = json.dumps(self.doc).encode()
        while len(js) % 4:
            js += b" "
        total = 12 + 8 + len(js) + 8 + len(self.bin)
        with open(glb_path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, total))
            f.write(struct.pack("<II", len(js), 0x4E4F534A) + js)
            f.write(struct.pack("<II", len(self.bin), 0x004E4942) + bytes(self.bin))


def yaw_quat(angle):
    return (0.0, math.sin(angle / 2), 0.0, math.cos(angle / 2))


def make_rocket():
    g = Gltf()
    body = g.material("Hull", (0.92, 0.92, 0.95, 1.0), metallic=0.4, roughness=0.35)
    accent = g.material("Accent", (0.85, 0.12, 0.08, 1.0), roughness=0.5)
    glass = g.material("Window", (0.15, 0.45, 0.85, 1.0), metallic=0.8, roughness=0.15)
    hull = g.mesh("Hull", [(cylinder(0.35, 1.6, 32, y0=0.3), body)])
    nose = g.mesh("Nose", [(cylinder(0.35, 0.7, 32, y0=1.9, top_radius=0.0), accent)])
    window = g.mesh("Window", [(cylinder(0.14, 0.06, 24, y0=0.0, caps=True), glass)])
    fin = g.mesh("Fin", [(box(0.05, 0.6, 0.4, cy=0.0), accent)])
    nozzle = g.mesh("Nozzle", [(cylinder(0.22, 0.3, 24, y0=0.0, top_radius=0.3), body)])
    fins = []
    for i in range(3):
        a = 2 * math.pi * i / 3
        fins.append(g.node(f"Fin {i + 1}", fin, translation=(math.cos(a) * 0.42, 0.6, -math.sin(a) * 0.42),
                           rotation=yaw_quat(a), root=False))
    # The window faces +Z: a flat disc turned to stand upright.
    s = math.sin(math.pi / 4)
    win = g.node("Window", window, translation=(0.0, 1.45, 0.33), rotation=(s, 0.0, 0.0, s), root=False)
    parts = [g.node("Hull", hull, root=False), g.node("Nose", nose, root=False),
             g.node("Nozzle", nozzle, root=False), win] + fins
    g.node("Rocket", None, children=parts)
    g.write_gltf(path("Models", "Rocket.gltf"), "Rocket.bin")


def crate_png():
    size = 64
    img = Image.new("RGB", (size, size), (150, 105, 60))
    d = ImageDraw.Draw(img)
    for y in range(0, size, 8):
        shade = 135 + (y * 7) % 30
        d.rectangle([4, y, size - 5, y + 6], fill=(shade, int(shade * 0.7), int(shade * 0.42)))
    d.rectangle([0, 0, size - 1, size - 1], outline=(90, 60, 30), width=4)
    d.line([4, 4, size - 5, size - 5], fill=(110, 75, 40), width=5)
    out = BytesIO()
    img.save(out, "PNG")
    return out.getvalue()


def make_crate():
    g = Gltf()
    texture = g.embedded_texture(crate_png())
    wood = g.material("Wood", (1.0, 1.0, 1.0, 1.0), roughness=0.8, texture=texture)
    mesh = g.mesh("Crate", [(box(1.0, 1.0, 1.0, cy=0.5), wood)])
    g.node("Crate", mesh)
    g.write_glb(path("Models", "Crate.glb"))


# ---------------------------------------------------------------------------------------------------------
# FBX (ASCII, centimetres): a stone pillar

def make_pillar():
    shaft = cylinder(0.25, 2.2, 8, y0=0.3)
    base = box(0.8, 0.3, 0.8, cy=0.15)
    cap = box(0.75, 0.25, 0.75, cy=2.625)
    verts, idx = merge(shaft, base, cap)
    positions = []
    for p, _, _ in verts:
        positions += [p[0] * 100, p[1] * 100, p[2] * 100]
    polygon = []
    normals = []
    uvs = []
    for t in range(0, len(idx), 3):
        tri = idx[t:t + 3]
        for k, v in enumerate(tri):
            polygon.append(v if k < 2 else -v - 1)
            normals += list(verts[v][1])
            uvs += list(verts[v][2])
    fmt = lambda values: ",".join(f"{x:.4g}" for x in values)
    text = f"""; FBX 7.4.0 project file
; A stone pillar in centimetres, written by AetherEngine's samples/SampleProject/Source/make_assets.py.
FBXHeaderExtension:  {{
	FBXHeaderVersion: 1003
	FBXVersion: 7400
	Creator: "AetherEngine make_assets.py"
}}
GlobalSettings:  {{
	Version: 1000
	Properties70:  {{
		P: "UpAxis", "int", "Integer", "",1
		P: "UpAxisSign", "int", "Integer", "",1
		P: "FrontAxis", "int", "Integer", "",2
		P: "FrontAxisSign", "int", "Integer", "",1
		P: "CoordAxis", "int", "Integer", "",0
		P: "CoordAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",1
	}}
}}
Objects:  {{
	Geometry: 1000, "Geometry::Pillar", "Mesh" {{
		Vertices: *{len(positions)} {{
			a: {fmt(positions)}
		}}
		PolygonVertexIndex: *{len(polygon)} {{
			a: {",".join(str(x) for x in polygon)}
		}}
		GeometryVersion: 124
		LayerElementNormal: 0 {{
			Version: 101
			Name: ""
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "Direct"
			Normals: *{len(normals)} {{
				a: {fmt(normals)}
			}}
		}}
		LayerElementUV: 0 {{
			Version: 101
			Name: "UVMap"
			MappingInformationType: "ByPolygonVertex"
			ReferenceInformationType: "Direct"
			UV: *{len(uvs)} {{
				a: {fmt(uvs)}
			}}
		}}
		LayerElementMaterial: 0 {{
			Version: 101
			Name: ""
			MappingInformationType: "AllSame"
			ReferenceInformationType: "IndexToDirect"
			Materials: *1 {{
				a: 0
			}}
		}}
		Layer: 0 {{
			Version: 100
			LayerElement:  {{
				Type: "LayerElementNormal"
				TypedIndex: 0
			}}
			LayerElement:  {{
				Type: "LayerElementUV"
				TypedIndex: 0
			}}
			LayerElement:  {{
				Type: "LayerElementMaterial"
				TypedIndex: 0
			}}
		}}
	}}
	Model: 2000, "Model::Pillar", "Mesh" {{
		Version: 232
		Properties70:  {{
		}}
		Shading: T
		Culling: "CullingOff"
	}}
	Material: 3000, "Material::Stone", "" {{
		Version: 102
		ShadingModel: "phong"
		Properties70:  {{
			P: "DiffuseColor", "Color", "", "A",0.72,0.68,0.6
		}}
	}}
}}
Connections:  {{
	C: "OO",2000,0
	C: "OO",1000,2000
	C: "OO",3000,2000
}}
"""
    with open(path("Models", "Pillar.fbx"), "w", newline="\n") as f:
        f.write(text)


# ---------------------------------------------------------------------------------------------------------
# Textures

def make_textures():
    size = 128
    bricks = Image.new("RGB", (size, size))
    normal = Image.new("RGB", (size, size))
    bp, npix = bricks.load(), normal.load()
    bw, bh, mortar = 32, 16, 2
    for y in range(size):
        row = y // bh
        for x in range(size):
            xo = (x + (bw // 2 if row % 2 else 0)) % size
            bx, by = xo % bw, y % bh
            edge = bx < mortar or by < mortar
            if edge:
                bp[x, y] = (190, 185, 175)
            else:
                seed = (xo // bw * 31 + row * 17) % 7
                noise = ((x * 13 + y * 7) % 11) - 5
                bp[x, y] = (150 + seed * 6 + noise, 60 + seed * 3 + noise, 45 + seed * 2 + noise)
            # Normals: bricks bulge, mortar is flat and sunk.
            nx = ny = 0.0
            if not edge:
                if bx < mortar + 2:
                    nx = -0.5
                elif bx > bw - 3:
                    nx = 0.5
                if by < mortar + 2:
                    ny = 0.5
                elif by > bh - 3:
                    ny = -0.5
            nz = math.sqrt(max(0.0, 1.0 - nx * nx - ny * ny))
            npix[x, y] = (int((nx * 0.5 + 0.5) * 255), int((ny * 0.5 + 0.5) * 255), int((nz * 0.5 + 0.5) * 255))
    bricks.save(path("Textures", "Bricks.png"))
    normal.save(path("Textures", "Bricks_normal.png"))

    grass = Image.new("RGB", (size, size))
    gp = grass.load()
    for y in range(size):
        for x in range(size):
            n = (math.sin(x * 0.9) * math.cos(y * 1.3) + math.sin((x + y) * 0.37)) * 12
            gp[x, y] = (int(70 + n), int(130 + n * 1.5), int(50 + n * 0.5))
    grass.save(path("Textures", "Grass.jpg"), quality=90)

    # A sprite with transparency (TGA keeps the alpha channel).
    marker = Image.new("RGBA", (64, 64), (0, 0, 0, 0))
    d = ImageDraw.Draw(marker)
    d.ellipse([4, 4, 59, 59], fill=(255, 200, 40, 255), outline=(120, 70, 0, 255), width=4)
    d.polygon([(32, 14), (38, 28), (52, 28), (41, 37), (45, 51), (32, 43), (19, 51), (23, 37), (12, 28), (26, 28)],
              fill=(255, 255, 255, 255))
    marker.save(path("Textures", "Marker.tga"))


def make_sky():
    # A small Radiance .hdr sky gradient: bright horizon, blue zenith, a warm sun spot.
    w, h = 64, 32
    rows = []
    for y in range(h):
        row = bytearray()
        for x in range(w):
            t = y / (h - 1)
            r, g, b = 0.25 + 1.6 * t ** 3, 0.45 + 1.5 * t ** 3, 1.1 + 0.8 * t ** 2
            dx, dy = (x - 44) / 4.0, (y - 9) / 4.0
            sun = 30.0 * math.exp(-(dx * dx + dy * dy))
            r, g, b = r + sun, g + sun * 0.9, b + sun * 0.7
            m = max(r, g, b)
            e = math.frexp(m)[1]
            scale = 256.0 / (2 ** e)
            row += bytes((min(255, int(r * scale)), min(255, int(g * scale)), min(255, int(b * scale)), e + 128))
        rows.append(bytes(row))
    with open(path("Textures", "Sky.hdr"), "wb") as f:
        f.write(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n" + f"-Y {h} +X {w}\n".encode())
        for row in rows:
            f.write(row)


if __name__ == "__main__":
    make_rocket()
    make_crate()
    make_pillar()
    make_textures()
    make_sky()
    print("Wrote the sample assets to", os.path.normpath(ASSETS))
