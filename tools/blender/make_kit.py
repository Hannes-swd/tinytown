# TinyTown – Bauteil-Kit für Häuser
#
# Erzeugt Fenster, Fensterläden, Tür, Schornstein und Blumenkasten als einzelne Objekte
# und exportiert sie als assets/kit/tt_kit.glb.
#
# Wichtig: Es werden KEINE festen Farben vergeben. Jedes Teil bekommt ein Material,
# dessen NAME eine Rolle ist (Wand, Rahmen, Glas, Laden, Tuer, Akzent, Metall, Pflanze,
# Bluete, Schornstein, Kasten). Das Spiel färbt die Rollen über austauschbare Farbvarianten.
#
# Aufruf (Hintergrund):
#   blender --background --factory-startup --python tools/blender/make_kit.py -- <ausgabe.glb>
#
# Maße in Metern. Blender: X rechts, Z oben, Wandoberfläche bei Y = 0,
# Vorderseite zeigt nach -Y (im Spiel nach außen). Ursprung = Mitte unten.

import math
import sys

import bmesh
import bpy

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
OUT = argv[0] if argv else "tt_kit.glb"

bpy.ops.wm.read_factory_settings(use_empty=True)

_materials = {}


def role(name):
    """Material, dessen Name die Rolle ist. Die Anzeigefarbe hier ist nur für Blender."""
    if name not in _materials:
        m = bpy.data.materials.new(name)
        m.diffuse_color = (0.8, 0.8, 0.8, 1.0)
        _materials[name] = m
    return _materials[name]


class Piece:
    """Ein Bauteil aus mehreren Quadern/Kugeln, je Teil eine Rolle."""

    def __init__(self, name):
        self.name = name
        self.bm = bmesh.new()
        self.roles = []

    def _slot(self, role_name):
        if role_name not in self.roles:
            self.roles.append(role_name)
        return self.roles.index(role_name)

    def box(self, role_name, x0, y0, z0, x1, y1, z1):
        slot = self._slot(role_name)
        res = bmesh.ops.create_cube(self.bm, size=1.0)
        verts = res["verts"]
        sx, sy, sz = x1 - x0, y1 - y0, z1 - z0
        cx, cy, cz = (x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2
        for v in verts:
            v.co.x = cx + v.co.x * sx
            v.co.y = cy + v.co.y * sy
            v.co.z = cz + v.co.z * sz
        for f in {f for v in verts for f in v.link_faces}:
            f.material_index = slot

    def ball(self, role_name, x, y, z, r, subdiv=1):
        slot = self._slot(role_name)
        res = bmesh.ops.create_icosphere(self.bm, subdivisions=subdiv, radius=r)
        for v in res["verts"]:
            v.co.x += x
            v.co.y += y
            v.co.z += z
        for f in {f for v in res["verts"] for f in v.link_faces}:
            f.material_index = slot

    def build(self, bevel=0.012):
        mesh = bpy.data.meshes.new(self.name)
        self.bm.to_mesh(mesh)
        self.bm.free()
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        for r in self.roles:
            mesh.materials.append(role(r))
        if bevel > 0:
            # Weiche Kanten: wirkt wie gegossener Kunststoff / Karton
            mod = obj.modifiers.new("Bevel", "BEVEL")
            mod.width = bevel
            mod.segments = 1  # eine Fase reicht für den Kunststoff-Look und spart Ecken
            mod.limit_method = "ANGLE"
        return obj


# ---------------------------------------------------------------------------
# Fenster (hoch, Sprossen, Sims, Sturz)  – Öffnung 1.0 x 1.5 m
# ---------------------------------------------------------------------------
def make_window(name, width=1.0, height=1.5, cross=True):
    p = Piece(name)
    hw = width / 2
    f = 0.08  # Rahmenstärke
    # Rahmen
    p.box("Rahmen", -hw - f, -0.10, 0.0, -hw, 0.02, height + 2 * f)
    p.box("Rahmen", hw, -0.10, 0.0, hw + f, 0.02, height + 2 * f)
    p.box("Rahmen", -hw - f, -0.10, height + f, hw + f, 0.02, height + 2 * f)
    p.box("Rahmen", -hw - f, -0.10, 0.0, hw + f, 0.02, f)
    # Glas, etwas zurückgesetzt
    p.box("Glas", -hw, -0.03, f, hw, 0.0, height + f)
    # Sprossen
    if cross:
        p.box("Rahmen", -0.025, -0.07, f, 0.025, -0.03, height + f)
        p.box("Rahmen", -hw, -0.07, f + height * 0.64, hw, -0.03, f + height * 0.64 + 0.05)
    # Fensterbank und Sturz
    p.box("Akzent", -hw - 0.16, -0.20, -0.07, hw + 0.16, 0.02, 0.0)
    p.box("Akzent", -hw - 0.14, -0.13, height + 2 * f, hw + 0.14, 0.02, height + 2 * f + 0.12)
    return p.build()


# ---------------------------------------------------------------------------
# Fensterläden (Lamellen), passend zu einem Fenster der Breite 1.0
# ---------------------------------------------------------------------------
def make_shutters(name, window_width=1.0, height=1.66):
    p = Piece(name)
    hw = window_width / 2 + 0.12
    w = window_width / 2 + 0.02  # Breite je Laden
    for side in (-1, 1):
        x0 = hw if side > 0 else -hw - w
        x1 = hw + w if side > 0 else -hw
        # Rahmen des Ladens
        p.box("Laden", x0, -0.10, 0.0, x1, -0.05, 0.06)
        p.box("Laden", x0, -0.10, height - 0.06, x1, -0.05, height)
        p.box("Laden", x0, -0.10, 0.0, x0 + 0.06, -0.05, height)
        p.box("Laden", x1 - 0.06, -0.10, 0.0, x1, -0.05, height)
        # Lamellen
        z = 0.10
        while z < height - 0.10:
            p.box("Laden", x0 + 0.05, -0.095, z, x1 - 0.05, -0.06, z + 0.045)
            z += 0.08
        # Scharniere
        hx = x0 + 0.02 if side < 0 else x1 - 0.02
        for hz in (0.25, height - 0.25):
            p.box("Metall", hx - 0.03, -0.11, hz - 0.03, hx + 0.03, -0.04, hz + 0.03)
    return p.build(bevel=0.006)


# ---------------------------------------------------------------------------
# Haustür mit Kassetten, Oberlicht, Vordach und Stufe
# ---------------------------------------------------------------------------
def make_door(name):
    p = Piece(name)
    hw, h = 0.55, 2.2
    p.box("Rahmen", -hw - 0.10, -0.12, 0.15, -hw, 0.02, h + 0.55)
    p.box("Rahmen", hw, -0.12, 0.15, hw + 0.10, 0.02, h + 0.55)
    p.box("Rahmen", -hw - 0.10, -0.12, h + 0.45, hw + 0.10, 0.02, h + 0.55)
    p.box("Rahmen", -hw, -0.10, h + 0.15, hw, 0.0, h + 0.20)
    p.box("Glas", -hw, -0.03, h + 0.20, hw, 0.0, h + 0.45)          # Oberlicht
    p.box("Tuer", -hw, -0.04, 0.15, hw, 0.0, h + 0.15)              # Türblatt
    for (x0, x1) in ((-hw + 0.08, -0.04), (0.04, hw - 0.08)):     # Kassetten
        p.box("Tuer", x0, -0.07, 0.35, x1, -0.04, 1.05)
        p.box("Tuer", x0, -0.07, 1.25, x1, -0.04, h - 0.05)
    p.ball("Metall", hw - 0.12, -0.09, 1.1, 0.035)                  # Klinke
    p.box("Sockel", -hw - 0.35, -0.55, 0.0, hw + 0.35, 0.02, 0.15)  # Stufe
    p.box("Akzent", -hw - 0.30, -0.65, h + 0.70, hw + 0.30, 0.02, h + 0.80)  # Vordach
    for side in (-1, 1):
        x = side * (hw + 0.22)
        p.box("Akzent", x - 0.03, -0.55, h + 0.56, x + 0.03, 0.0, h + 0.70)  # Konsolen
    return p.build()


# ---------------------------------------------------------------------------
# Schornstein
# ---------------------------------------------------------------------------
def make_chimney(name):
    p = Piece(name)
    p.box("Schornstein", -0.30, -0.30, 0.0, 0.30, 0.30, 1.7)
    p.box("Akzent", -0.38, -0.38, 1.7, 0.38, 0.38, 1.8)
    p.box("Schornstein", -0.18, -0.18, 1.8, 0.18, 0.18, 1.95)
    return p.build()


# ---------------------------------------------------------------------------
# Blumenkasten mit Pflanzen
# ---------------------------------------------------------------------------
def make_flowerbox(name):
    p = Piece(name)
    p.box("Kasten", -0.62, -0.26, 0.0, 0.62, 0.0, 0.20)
    import random
    rnd = random.Random(7)
    x = -0.52
    while x <= 0.52:
        p.ball("Pflanze", x, -0.13 + rnd.uniform(-0.04, 0.04), 0.24, rnd.uniform(0.08, 0.11))
        if rnd.random() < 0.7:
            p.ball("Bluete", x + rnd.uniform(-0.04, 0.04), -0.18, 0.32 + rnd.uniform(0, 0.06), 0.05, subdiv=1)
        x += 0.13
    return p.build(bevel=0.008)


# ---------------------------------------------------------------------------
# Schaufenster für Läden im Erdgeschoss (2.4 m breit), mit Schild darüber
# ---------------------------------------------------------------------------
def make_shopfront(name):
    p = Piece(name)
    hw, h = 1.2, 2.5
    p.box("Rahmen", -hw - 0.10, -0.12, 0.0, -hw, 0.02, h + 0.1)
    p.box("Rahmen", hw, -0.12, 0.0, hw + 0.10, 0.02, h + 0.1)
    p.box("Rahmen", -hw - 0.10, -0.12, h, hw + 0.10, 0.02, h + 0.1)
    p.box("Sockel", -hw, -0.10, 0.0, hw, 0.02, 0.45)               # Brüstung
    p.box("Rahmen", -hw, -0.11, 0.45, hw, 0.02, 0.52)
    p.box("Glas", -hw, -0.03, 0.52, hw, 0.0, h)
    p.box("Rahmen", -0.03, -0.08, 0.52, 0.03, -0.03, h)           # Mittelpfosten
    p.box("Rahmen", -hw, -0.08, h - 0.55, hw, -0.03, h - 0.50)    # Kämpfer
    p.box("Schild", -hw - 0.05, -0.16, h + 0.15, hw + 0.05, 0.02, h + 0.55)  # Ladenschild
    return p.build(bevel=0.01)


# ---------------------------------------------------------------------------
# Markise (schräg, mit Volant), passt über ein Schaufenster
# ---------------------------------------------------------------------------
def make_awning(name, width=2.6):
    p = Piece(name)
    hw = width / 2
    depth, drop = 1.1, 0.45
    # schräge Bahn aus Streifen (abwechselnd Markise / Markise2)
    stripes = 8
    sw = width / stripes
    mesh_obj = None
    for i in range(stripes):
        x0 = -hw + i * sw
        role_name = "Markise" if i % 2 == 0 else "Markise2"
        slot = p._slot(role_name)
        verts = [
            p.bm.verts.new((x0, 0.0, 0.0)),
            p.bm.verts.new((x0 + sw, 0.0, 0.0)),
            p.bm.verts.new((x0 + sw, -depth, -drop)),
            p.bm.verts.new((x0, -depth, -drop)),
        ]
        f = p.bm.faces.new(verts)
        f.material_index = slot
        # Volant vorne
        v2 = [
            p.bm.verts.new((x0, -depth, -drop)),
            p.bm.verts.new((x0 + sw, -depth, -drop)),
            p.bm.verts.new((x0 + sw, -depth, -drop - 0.22)),
            p.bm.verts.new((x0, -depth, -drop - 0.22)),
        ]
        f2 = p.bm.faces.new(v2)
        f2.material_index = slot
    p.box("Metall", -hw, -0.06, -0.06, hw, 0.0, 0.02)  # Halterung an der Wand
    obj = p.build(bevel=0.0)
    # Fläche beidseitig sichtbar machen: kleine Dicke
    mod = obj.modifiers.new("Solid", "SOLIDIFY")
    mod.thickness = 0.03
    return obj


# ---------------------------------------------------------------------------
# Rundbogenfenster mit Schlussstein (Öffnung 1.0 breit, 1.3 bis Bogenansatz)
# ---------------------------------------------------------------------------
def make_arch_window(name, width=1.0, rect_h=1.3, segments=10):
    p = Piece(name)
    hw = width / 2
    f = 0.08
    r_in, r_out = hw, hw + f
    cz = f + rect_h  # Mittelpunkt des Bogens
    # Pfosten und unterer Rahmen
    p.box("Rahmen", -hw - f, -0.10, 0.0, -hw, 0.02, cz)
    p.box("Rahmen", hw, -0.10, 0.0, hw + f, 0.02, cz)
    p.box("Rahmen", -hw - f, -0.10, 0.0, hw + f, 0.02, f)
    # Bogen als Ring aus Vierecken, nach hinten ausgezogen
    slot = p._slot("Rahmen")
    for i in range(segments):
        a0 = math.pi * i / segments
        a1 = math.pi * (i + 1) / segments
        ring = [(math.cos(a0) * r_out, math.sin(a0) * r_out), (math.cos(a1) * r_out, math.sin(a1) * r_out),
                (math.cos(a1) * r_in, math.sin(a1) * r_in), (math.cos(a0) * r_in, math.sin(a0) * r_in)]
        front = [p.bm.verts.new((x, -0.10, cz + z)) for (x, z) in ring]
        back = [p.bm.verts.new((x, 0.02, cz + z)) for (x, z) in ring]
        faces = [p.bm.faces.new(front), p.bm.faces.new(list(reversed(back)))]
        for k in range(4):
            faces.append(p.bm.faces.new([front[k], front[(k + 1) % 4], back[(k + 1) % 4], back[k]]))
        for face in faces:
            face.material_index = slot
    # Glas: Rechteck + Halbkreis
    gslot = p._slot("Glas")
    pts = [(-hw, f), (hw, f)] + [(math.cos(math.pi * i / segments) * r_in, cz + math.sin(math.pi * i / segments) * r_in)
                                  for i in range(segments + 1)]
    glass = p.bm.faces.new([p.bm.verts.new((x, -0.02, z)) for (x, z) in pts])
    glass.material_index = gslot
    # Sprosse, Schlussstein, Fensterbank
    p.box("Rahmen", -0.025, -0.07, f, 0.025, -0.03, cz + r_in)
    p.box("Rahmen", -hw, -0.07, cz - 0.03, hw, -0.03, cz + 0.02)
    p.box("Akzent", -0.10, -0.14, cz + r_out - 0.06, 0.10, 0.02, cz + r_out + 0.16)
    p.box("Akzent", -hw - 0.16, -0.20, -0.07, hw + 0.16, 0.02, 0.0)
    return p.build(bevel=0.008)


# ---------------------------------------------------------------------------
# Balkon (2.6 m breit, 1.0 m tief) mit Geländer und Konsolen
# ---------------------------------------------------------------------------
def make_balcony(name, width=2.6, depth=1.0):
    p = Piece(name)
    hw = width / 2
    p.box("Akzent", -hw, -depth, -0.15, hw, 0.0, 0.0)            # Platte
    for side in (-1, 1):                                          # Konsolen
        x = side * (hw - 0.3)
        p.box("Akzent", x - 0.06, -depth * 0.8, -0.45, x + 0.06, 0.0, -0.15)
    h = 1.0
    p.box("Metall", -hw, -depth, h - 0.05, hw, -depth + 0.05, h)  # Handlauf vorne
    p.box("Metall", -hw, -depth, h - 0.05, -hw + 0.05, 0.0, h)    # Handlauf Seiten
    p.box("Metall", hw - 0.05, -depth, h - 0.05, hw, 0.0, h)
    p.box("Metall", -hw, -depth, 0.08, hw, -depth + 0.04, 0.12)   # unterer Stab
    x = -hw
    while x <= hw + 1e-3:                                         # Stäbe
        p.box("Metall", x - 0.015, -depth, 0.0, x + 0.015, -depth + 0.03, h)
        x += 0.13
    for y in (-depth * 0.66, -depth * 0.33):
        for side in (-1, 1):
            xx = side * hw
            p.box("Metall", xx - 0.015, y - 0.015, 0.0, xx + 0.015, y + 0.015, h)
    return p.build(bevel=0.004)


# ---------------------------------------------------------------------------
# Wolle / Watte: klumpige Kugeln, mit Rauschen verformt (wie Bastel-Bäume im Diorama)
# ---------------------------------------------------------------------------
WOOL_ROLES = {"Laub", "Laub2", "Ranke", "Ranke2"}

_wool_tex = None


def wool_textures():
    global _wool_tex
    if _wool_tex is None:
        coarse = bpy.data.textures.new("WolleGrob", "CLOUDS")
        coarse.noise_scale = 0.18
        fine = bpy.data.textures.new("WolleFein", "CLOUDS")
        fine.noise_scale = 0.035
        _wool_tex = (coarse, fine)
    return _wool_tex


def finish_wool(p, strength=1.0):
    """Baut das Objekt, verformt nur die Woll-Teile (Vertex-Gruppe) und glättet sie."""
    obj = p.build(bevel=0.0)
    mesh = obj.data
    group = obj.vertex_groups.new(name="wolle")
    wool_slots = {i for i, m in enumerate(mesh.materials) if m.name in WOOL_ROLES}
    verts = set()
    for poly in mesh.polygons:
        if poly.material_index in wool_slots:
            poly.use_smooth = True
            verts.update(poly.vertices)
    group.add(list(verts), 1.0, "REPLACE")
    coarse, fine = wool_textures()
    for tex, s in ((coarse, 0.16), (fine, 0.035)):
        mod = obj.modifiers.new("Wolle", "DISPLACE")
        mod.texture = tex
        mod.strength = s * strength
        mod.mid_level = 0.5
        mod.vertex_group = "wolle"
    return obj


def blob(p, role_name, x, y, z, r, sx=1.0, sy=1.0, sz=1.0, subdiv=3):
    """Woll-Kugel; Blender-Koordinaten (y = Tiefe, z = oben)."""
    slot = p._slot(role_name)
    res = bmesh.ops.create_icosphere(p.bm, subdivisions=subdiv, radius=r)
    for v in res["verts"]:
        v.co.x = x + v.co.x * sx
        v.co.y = y + v.co.y * sy
        v.co.z = z + v.co.z * sz
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = slot


def trunk(p, x, y, z0, h, r0, r1, lean=(0.0, 0.0)):
    slot = p._slot("Stamm")
    res = bmesh.ops.create_cone(p.bm, cap_ends=True, cap_tris=False, segments=8, radius1=r0, radius2=r1, depth=h)
    for v in res["verts"]:
        t = (v.co.z + h / 2) / h
        v.co.x += x + lean[0] * t
        v.co.y += y + lean[1] * t
        v.co.z += z0 + h / 2
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = slot


def make_tree_round(name, seed):
    import random
    rnd = random.Random(seed)
    p = Piece(name)
    trunk(p, 0, 0, 0, 2.0, 0.17, 0.10)
    trunk(p, 0, 0, 1.3, 1.1, 0.07, 0.04, lean=(0.55, 0.2))
    trunk(p, 0, 0, 1.4, 1.0, 0.07, 0.04, lean=(-0.5, -0.25))
    blob(p, "Laub", 0, 0, 2.6, 1.15)
    for i in range(7):
        a = rnd.uniform(0, 2 * math.pi)
        d = rnd.uniform(0.55, 0.95)
        blob(p, "Laub" if i % 3 else "Laub2", math.cos(a) * d, math.sin(a) * d, 2.4 + rnd.uniform(-0.35, 0.6),
             rnd.uniform(0.55, 0.85))
    return finish_wool(p)


def make_tree_poplar(name, seed):
    import random
    rnd = random.Random(seed)
    p = Piece(name)
    trunk(p, 0, 0, 0, 1.6, 0.14, 0.09)
    z = 1.5
    for i in range(6):
        r = 0.75 - i * 0.08
        blob(p, "Laub" if i % 2 else "Laub2", rnd.uniform(-0.12, 0.12), rnd.uniform(-0.12, 0.12), z, r, sz=1.35)
        z += r * 1.35
    return finish_wool(p, 0.8)


def make_tree_conifer(name, seed):
    import random
    rnd = random.Random(seed)
    p = Piece(name)
    # Tanne aus Watte: Stapel aus Wollkugeln, nach oben kleiner und etwas gestreckt
    trunk(p, 0, 0, 0, 1.4, 0.14, 0.10)
    z = 1.0
    r = 1.05
    for i in range(6):
        blob(p, "Laub" if i % 2 == 0 else "Laub2", rnd.uniform(-0.06, 0.06), rnd.uniform(-0.06, 0.06), z, r,
             sz=0.75)
        z += r * 0.8
        r *= 0.78
    blob(p, "Laub2", 0, 0, z + 0.05, 0.16, sz=1.6)  # Spitze
    return finish_wool(p, 0.7)


def make_bush(name, seed):
    import random
    rnd = random.Random(seed)
    p = Piece(name)
    for i in range(4):
        a = rnd.uniform(0, 2 * math.pi)
        d = rnd.uniform(0.0, 0.45)
        r = rnd.uniform(0.38, 0.6)
        blob(p, "Laub" if i % 2 else "Laub2", math.cos(a) * d, math.sin(a) * d, r * 0.7, r, sz=0.85)
    return finish_wool(p, 0.8)


def make_ivy(name, seed):
    """Flaches Efeu-Büschel für Fassaden; wächst nach -Y aus der Wand."""
    import random
    rnd = random.Random(seed)
    p = Piece(name)
    for i in range(9):
        x = rnd.uniform(-0.32, 0.32)
        z = rnd.uniform(0.0, 0.6)
        blob(p, "Ranke" if i % 3 else "Ranke2", x, -0.06, z, rnd.uniform(0.12, 0.2), sy=0.55, subdiv=2)
    return finish_wool(p, 0.35)


make_window("window_tall")
make_arch_window("window_arch")
make_tree_round("tree_round", 1)
make_tree_round("tree_round_b", 5)
make_tree_poplar("tree_poplar", 2)
make_tree_conifer("tree_conifer", 3)
make_bush("bush", 4)
make_ivy("ivy_patch", 6)
make_balcony("balcony")
make_window("window_small", width=0.8, height=1.1)
make_shutters("shutters_tall")
make_door("door_main")


# ---------------------------------------------------------------------------
# Straßenlaterne (Altstadt): Sockel, schlanker Mast, Laternenkopf mit Glas
# Lichtpunkt im Spiel: (0, 3.72, 0) – muss zu main.cpp (kLampLightHeight) passen
# ---------------------------------------------------------------------------
def cyl(p, role_name, z0, z1, r0, r1, segments=12, x=0.0, y=0.0, rot=0.0):
    slot = p._slot(role_name)
    res = bmesh.ops.create_cone(p.bm, cap_ends=True, cap_tris=False, segments=segments,
                                radius1=r0, radius2=r1, depth=z1 - z0)
    c, s = math.cos(rot), math.sin(rot)
    for v in res["verts"]:
        vx, vy = v.co.x, v.co.y
        v.co.x = x + vx * c - vy * s
        v.co.y = y + vx * s + vy * c
        v.co.z += (z0 + z1) / 2
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = slot


def make_street_lamp(name):
    p = Piece(name)
    q = math.pi / 4  # Vierkant-Teile über Eck gedreht -> Seiten zeigen nach vorne
    cyl(p, "Metall", 0.00, 0.10, 0.20, 0.20, 8)          # Fußplatte
    cyl(p, "Metall", 0.10, 0.55, 0.16, 0.11, 8)          # Sockel
    cyl(p, "Metall", 0.55, 0.62, 0.13, 0.13, 12)         # Ring
    cyl(p, "Metall", 0.62, 3.25, 0.065, 0.045, 10)       # Mast
    cyl(p, "Metall", 1.40, 1.46, 0.08, 0.08, 10)         # Zierring
    cyl(p, "Metall", 3.25, 3.36, 0.10, 0.12, 10)         # Kragen
    cyl(p, "Metall", 3.36, 3.44, 0.12, 0.17, 4, rot=q)   # Laternenboden
    cyl(p, "Leuchte", 3.44, 3.98, 0.15, 0.22, 4, rot=q)  # Glas (leuchtet)
    # Eckstreben am Glas
    for k in range(4):
        a = q + k * math.pi / 2
        x0, y0 = math.cos(a) * 0.152, math.sin(a) * 0.152
        x1, y1 = math.cos(a) * 0.222, math.sin(a) * 0.222
        steps = 4
        for i in range(steps):
            t0, t1 = i / steps, (i + 1) / steps
            za, zb = 3.44 + 0.54 * t0, 3.44 + 0.54 * t1
            xa, ya = x0 + (x1 - x0) * t0, y0 + (y1 - y0) * t0
            p.box("Metall", xa - 0.018, ya - 0.018, za, xa + 0.018, ya + 0.018, zb)
    cyl(p, "Metall", 3.98, 4.04, 0.27, 0.27, 4, rot=q)   # Dachrand
    cyl(p, "Metall", 4.04, 4.26, 0.25, 0.04, 4, rot=q)   # Dach
    p.ball("Metall", 0.0, 0.0, 4.31, 0.05, subdiv=1)      # Knauf
    return p.build(bevel=0.006)
make_chimney("chimney")
make_flowerbox("flowerbox")
make_shopfront("shopfront")
make_awning("awning")
make_street_lamp("street_lamp")

bpy.ops.export_scene.gltf(
    filepath=OUT,
    export_format="GLB",
    export_apply=True,       # Bevel anwenden
    export_yup=True,         # Spiel: y nach oben
    export_materials="EXPORT",
)
print("TT_KIT_OK", OUT)
