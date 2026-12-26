# TinyTown – Bauteil-Kit (Winterstadt)
#
# Erzeugt alle Bauteile (Fenster, Türen, Laterne, Bäume, Büsche, Efeu, Eiszapfen ...) als
# einzelne Objekte und exportiert sie als assets/kit/tt_kit.glb.
#
# Stil: "Detail-Miniatur" – echte Strukturen wie im Modellbau: Bäume aus echten Ästen und
# Nadelzweigen, profilierte Gesimse und Fensterbänke, Kassettentüren, Lamellenläden.
# Schnee wird NICHT modelliert: der Shader legt ihn auf alles, was nach oben zeigt.
#
# Wichtig: Es werden KEINE festen Farben vergeben. Jedes Teil bekommt ein Material, dessen
# NAME eine Rolle ist (Wand, Rahmen, Glas, Laden, Tuer, Akzent, Metall, Laub, Stamm, Eis ...).
# Das Spiel färbt die Rollen über austauschbare Farbvarianten (src/city/HouseStyle.cpp).
#
# Aufruf (Hintergrund):
#   blender --background --factory-startup --python tools/blender/make_kit.py -- <ausgabe.glb>
#
# Maße in Metern. Blender: X rechts, Z oben, Wandoberfläche bei Y = 0,
# Vorderseite zeigt nach -Y (im Spiel nach außen). Ursprung = Mitte unten.

import math
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
OUT = argv[0] if argv else "tt_kit.glb"

bpy.ops.wm.read_factory_settings(use_empty=True)

UP = Vector((0.0, 0.0, 1.0))
_materials = {}


def role(name):
    """Material, dessen Name die Rolle ist. Die Anzeigefarbe hier ist nur für Blender."""
    if name not in _materials:
        m = bpy.data.materials.new(name)
        m.diffuse_color = (0.8, 0.8, 0.8, 1.0)
        _materials[name] = m
    return _materials[name]


# ===========================================================================
# Baukasten für Geometrie
# ===========================================================================
class Piece:
    """Ein Bauteil aus vielen Einzelteilen, je Teil eine Rolle."""

    def __init__(self, name):
        self.name = name
        self.bm = bmesh.new()
        self.roles = []

    def _slot(self, role_name):
        if role_name not in self.roles:
            self.roles.append(role_name)
        return self.roles.index(role_name)

    def _assign(self, faces, role_name, smooth=False, recalc=False):
        slot = self._slot(role_name)
        faces = list(faces)
        for f in faces:
            f.material_index = slot
            f.smooth = smooth
        if recalc and faces:
            bmesh.ops.recalc_face_normals(self.bm, faces=faces)
        return faces

    @staticmethod
    def _faces_of(verts):
        return {f for v in verts for f in v.link_faces}

    # --- Grundkörper -------------------------------------------------------------
    def box(self, role_name, x0, y0, z0, x1, y1, z1):
        res = bmesh.ops.create_cube(self.bm, size=1.0)
        sx, sy, sz = abs(x1 - x0), abs(y1 - y0), abs(z1 - z0)
        cx, cy, cz = (x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2
        for v in res["verts"]:
            v.co.x = cx + v.co.x * sx
            v.co.y = cy + v.co.y * sy
            v.co.z = cz + v.co.z * sz
        self._assign(self._faces_of(res["verts"]), role_name)

    def box_m(self, role_name, matrix, sx, sy, sz):
        """Quader mit Mittelpunkt/Drehung aus einer Matrix (für schräge Lamellen, Streben)."""
        m = matrix @ Matrix.Diagonal((sx, sy, sz, 1.0))
        res = bmesh.ops.create_cube(self.bm, size=1.0, matrix=m)
        self._assign(self._faces_of(res["verts"]), role_name)

    def ball(self, role_name, x, y, z, r, subdiv=1, sx=1.0, sy=1.0, sz=1.0, smooth=True):
        m = Matrix.Translation((x, y, z)) @ Matrix.Diagonal((sx, sy, sz, 1.0))
        res = bmesh.ops.create_icosphere(self.bm, subdivisions=subdiv, radius=r, matrix=m)
        self._assign(self._faces_of(res["verts"]), role_name, smooth=smooth)

    def cyl(self, role_name, z0, z1, r0, r1, segments=12, x=0.0, y=0.0, rot=0.0, smooth=False):
        """Senkrechter (Kegel-)Zylinder von z0 bis z1."""
        m = Matrix.Translation((x, y, (z0 + z1) / 2)) @ Matrix.Rotation(rot, 4, "Z")
        res = bmesh.ops.create_cone(self.bm, cap_ends=True, cap_tris=False, segments=segments,
                                    radius1=r0, radius2=r1, depth=z1 - z0, matrix=m)
        self._assign(self._faces_of(res["verts"]), role_name, smooth=smooth)

    def rod(self, role_name, a, b, r0, r1=None, segments=6, smooth=True):
        """Stab zwischen zwei Punkten (beliebige Richtung)."""
        a, b = Vector(a), Vector(b)
        d = b - a
        length = d.length
        if length < 1e-5:
            return
        rot = d.to_track_quat("Z", "Y").to_matrix().to_4x4()
        m = Matrix.Translation((a + b) / 2) @ rot
        res = bmesh.ops.create_cone(self.bm, cap_ends=True, cap_tris=False, segments=segments,
                                    radius1=r0, radius2=r0 if r1 is None else r1, depth=length, matrix=m)
        self._assign(self._faces_of(res["verts"]), role_name, smooth=smooth)

    def tube(self, role_name, pts, radii, sides=6, smooth=True, tip=True):
        """Rohr entlang eines Pfades (Äste, Ranken, Schnörkel). Ende spitz zulaufend."""
        pts = [Vector(p) for p in pts]
        if len(pts) < 2:
            return
        t0 = (pts[1] - pts[0]).normalized()
        helper = Vector((0, 0, 1)) if abs(t0.z) < 0.9 else Vector((1, 0, 0))
        u = t0.cross(helper).normalized()
        rings = []
        for i, p in enumerate(pts):
            if i == 0:
                t = pts[1] - pts[0]
            elif i == len(pts) - 1:
                t = pts[-1] - pts[-2]
            else:
                t = pts[i + 1] - pts[i - 1]
            t.normalize()
            u = (u - t * u.dot(t)).normalized()  # Rahmen mitführen (keine Verdrehung)
            w = t.cross(u)
            ring = []
            for k in range(sides):
                a = 2.0 * math.pi * k / sides
                ring.append(self.bm.verts.new(p + (u * math.cos(a) + w * math.sin(a)) * radii[i]))
            rings.append(ring)
        faces = []
        for k in range(len(rings) - 1):
            ra, rb = rings[k], rings[k + 1]
            for i in range(sides):
                j = (i + 1) % sides
                faces.append(self.bm.faces.new((ra[i], ra[j], rb[j], rb[i])))
        if tip:
            t = (pts[-1] - pts[-2]).normalized()
            apex = self.bm.verts.new(pts[-1] + t * radii[-1] * 1.5)
            last = rings[-1]
            for i in range(sides):
                faces.append(self.bm.faces.new((last[i], last[(i + 1) % sides], apex)))
        self._assign(faces, role_name, smooth=smooth)

    def lathe(self, role_name, profile, segments=12, x=0.0, y=0.0, rot=0.0, smooth=True):
        """Drehkörper: profile = [(radius, z), ...] von unten nach oben."""
        rings = []
        for (r, z) in profile:
            if r < 1e-5:
                rings.append([self.bm.verts.new((x, y, z))])
            else:
                rings.append([self.bm.verts.new((x + r * math.cos(rot + 2 * math.pi * k / segments),
                                                 y + r * math.sin(rot + 2 * math.pi * k / segments), z))
                              for k in range(segments)])
        faces = []
        for k in range(len(rings) - 1):
            ra, rb = rings[k], rings[k + 1]
            for i in range(segments):
                j = (i + 1) % segments
                if len(ra) == 1 and len(rb) == 1:
                    continue
                if len(ra) == 1:
                    faces.append(self.bm.faces.new((ra[0], rb[j], rb[i])))
                elif len(rb) == 1:
                    faces.append(self.bm.faces.new((ra[i], ra[j], rb[0])))
                else:
                    faces.append(self.bm.faces.new((ra[i], ra[j], rb[j], rb[i])))
        if len(rings[0]) > 1:
            faces.append(self.bm.faces.new(list(reversed(rings[0]))))
        if len(rings[-1]) > 1:
            faces.append(self.bm.faces.new(rings[-1]))
        self._assign(faces, role_name, smooth=smooth, recalc=True)

    def prism(self, role_name, profile, axis, a0, a1, smooth=False):
        """Profil (2D) entlang einer Achse ausgezogen (Gesimse, Fensterbänke, Konsolen).
        axis 'x': profile = [(y, z)], von x=a0 bis a1;  'y': [(x, z)];  'z': [(x, y)]."""
        def at(u, v, s):
            if axis == "x":
                return (s, u, v)
            if axis == "y":
                return (u, s, v)
            return (u, v, s)
        va = [self.bm.verts.new(at(u, v, a0)) for (u, v) in profile]
        vb = [self.bm.verts.new(at(u, v, a1)) for (u, v) in profile]
        n = len(profile)
        faces = [self.bm.faces.new(va), self.bm.faces.new(list(reversed(vb)))]
        for i in range(n):
            j = (i + 1) % n
            faces.append(self.bm.faces.new((va[i], va[j], vb[j], vb[i])))
        self._assign(faces, role_name, smooth=smooth, recalc=True)

    def panel(self, role_name, x0, x1, z0, z1, y_back, y_front, inset):
        """Erhabene Kassette (Pyramidenstumpf) auf einer Fläche bei y_back, nach -Y vorstehend."""
        bv = [self.bm.verts.new(c) for c in ((x0, y_back, z0), (x1, y_back, z0), (x1, y_back, z1), (x0, y_back, z1))]
        fv = [self.bm.verts.new(c) for c in ((x0 + inset, y_front, z0 + inset), (x1 - inset, y_front, z0 + inset),
                                             (x1 - inset, y_front, z1 - inset), (x0 + inset, y_front, z1 - inset))]
        faces = [self.bm.faces.new(fv), self.bm.faces.new(list(reversed(bv)))]
        for i in range(4):
            j = (i + 1) % 4
            faces.append(self.bm.faces.new((bv[i], bv[j], fv[j], fv[i])))
        self._assign(faces, role_name, recalc=True)

    def sheet(self, role_name, rows, up_hint=UP, smooth=True):
        """Fläche aus Punktreihen (rows[i] = Punkte quer), Normale zeigt Richtung up_hint."""
        grid = [[self.bm.verts.new(p) for p in row] for row in rows]
        faces = []
        for i in range(len(grid) - 1):
            for j in range(len(grid[i]) - 1):
                f = self.bm.faces.new((grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j]))
                f.normal_update()
                if f.normal.dot(up_hint) < 0:
                    f.normal_flip()
                faces.append(f)
        self._assign(faces, role_name, smooth=smooth)

    def polygon(self, role_name, pts, up_hint=None, smooth=False):
        f = self.bm.faces.new([self.bm.verts.new(p) for p in pts])
        f.normal_update()
        if up_hint is not None and f.normal.dot(up_hint) < 0:
            f.normal_flip()
        self._assign([f], role_name, smooth=smooth)

    # --- Fertigstellen ---------------------------------------------------------------
    def build(self, bevel=0.0):
        mesh = bpy.data.meshes.new(self.name)
        self.bm.normal_update()
        self.bm.to_mesh(mesh)
        self.bm.free()
        obj = bpy.data.objects.new(self.name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        for r in self.roles:
            mesh.materials.append(role(r))
        if bevel > 0:
            # Fase an scharfen Kanten: Licht fängt sich an den Kanten wie bei einem echten Modell
            mod = obj.modifiers.new("Bevel", "BEVEL")
            mod.width = bevel
            mod.segments = 1
            mod.limit_method = "ANGLE"
        return obj


# ===========================================================================
# Fassaden-Bauteile
# ===========================================================================
def sill(p, hw, depth=0.21, extra=0.16):
    """Profilierte Steinfensterbank mit Tropfkante (Oberkante bei z = 0)."""
    prof = [(0.03, 0.0), (-depth + 0.01, -0.012), (-depth - 0.006, -0.022), (-depth - 0.006, -0.055),
            (-depth + 0.01, -0.068), (-depth + 0.045, -0.068), (-depth + 0.05, -0.058), (-depth + 0.06, -0.068),
            (0.03, -0.068)]
    p.prism("Akzent", prof, "x", -hw - extra, hw + extra)


def hood(p, hw, z, extra=0.20):
    """Verdachung über dem Fenster: Platte mit Karnies-Profil (Oberseite flach: dort liegt Schnee)."""
    prof = [(0.03, 0.0), (-0.035, 0.0), (-0.035, 0.022), (-0.06, 0.03), (-0.085, 0.05), (-0.105, 0.08),
            (-0.13, 0.095), (-0.145, 0.10), (-0.145, 0.135), (0.03, 0.135)]
    p.prism("Akzent", [(y, z + v) for (y, v) in prof], "x", -hw - extra, hw + extra)


def surround(p, hw, z0, z1, band=0.12):
    """Faschen: flacher Putzrahmen um die Öffnung, mit innerer Stufe."""
    p.box("Akzent", -hw - 0.08 - band, -0.025, z0, -hw - 0.08, 0.0, z1)
    p.box("Akzent", hw + 0.08, -0.025, z0, hw + 0.08 + band, 0.0, z1)
    p.box("Akzent", -hw - 0.08 - band, -0.025, z1 - 0.001, hw + 0.08 + band, 0.0, z1 + band * 0.8)
    # innere Stufe (Laibungskante)
    p.box("Akzent", -hw - 0.08 - 0.03, -0.04, z0, -hw - 0.08, -0.02, z1)
    p.box("Akzent", hw + 0.08, -0.04, z0, hw + 0.08 + 0.03, -0.02, z1)


def sash(p, x0, x1, z0, z1, bars_h=0, bars_v=0, rail=0.045):
    """Fensterflügel: Rahmen + Sprossen, vor dem Glas."""
    y0, y1 = -0.072, -0.03
    p.box("Rahmen", x0, y0, z0, x0 + rail, y1, z1)
    p.box("Rahmen", x1 - rail, y0, z0, x1, y1, z1)
    p.box("Rahmen", x0, y0, z0, x1, y1, z0 + rail * 1.3)   # unteres Wetterschenkel-Holz
    p.box("Rahmen", x0, y0, z1 - rail, x1, y1, z1)
    p.box("Rahmen", x0 + rail, y0 - 0.012, z0 + rail * 1.3, x1 - rail, y0 + 0.012, z0 + rail * 1.3 + 0.02)  # Wetterschenkel
    for k in range(1, bars_h + 1):
        z = z0 + (z1 - z0) * k / (bars_h + 1)
        p.box("Rahmen", x0 + rail, -0.062, z - 0.011, x1 - rail, -0.034, z + 0.011)
    for k in range(1, bars_v + 1):
        x = x0 + (x1 - x0) * k / (bars_v + 1)
        p.box("Rahmen", x - 0.011, -0.062, z0 + rail, x + 0.011, -0.034, z1 - rail)


def make_window(name, width=1.0, height=1.5, leaves=2):
    """Kastenfenster: Blendrahmen, zwei Flügel mit Sprossen, Oberlicht, Faschen, Bank, Verdachung."""
    p = Piece(name)
    hw = width / 2
    f = 0.07
    top = height + 2 * f
    surround(p, hw, 0.0, top)
    # Blendrahmen
    p.box("Rahmen", -hw - f, -0.09, 0.0, -hw, 0.02, top)
    p.box("Rahmen", hw, -0.09, 0.0, hw + f, 0.02, top)
    p.box("Rahmen", -hw - f, -0.09, height + f, hw + f, 0.02, top)
    p.box("Rahmen", -hw - f, -0.09, 0.0, hw + f, 0.02, f)
    # Glas (eine Ebene: dahinter rechnet der Shader das Zimmer)
    p.box("Glas", -hw, -0.03, f, hw, 0.0, height + f)
    # Oberlicht + Flügel
    z_tr = f + height * 0.72
    p.box("Rahmen", -hw, -0.085, z_tr, hw, -0.03, z_tr + 0.055)          # Kämpfer
    if leaves == 2:
        p.box("Rahmen", -0.028, -0.085, f, 0.028, -0.03, z_tr)            # Mittelpfosten
        sash(p, -hw, -0.028, f, z_tr, bars_h=1)
        sash(p, 0.028, hw, f, z_tr, bars_h=1)
        sash(p, -hw, hw, z_tr + 0.055, height + f, bars_v=1, rail=0.035)
        # Griff (Olive) am rechten Flügel
        p.box("Metall", 0.045, -0.10, z_tr * 0.55, 0.062, -0.072, z_tr * 0.55 + 0.10)
    else:
        sash(p, -hw, hw, f, z_tr, bars_h=1, bars_v=1)
        sash(p, -hw, hw, z_tr + 0.055, height + f, rail=0.035)
        p.box("Metall", hw - 0.07, -0.10, z_tr * 0.5, hw - 0.055, -0.072, z_tr * 0.5 + 0.08)
    sill(p, hw)
    hood(p, hw, top + 0.08)
    return p.build(bevel=0.005)


def make_arch_window(name, width=1.0, rect_h=1.3, segments=12):
    """Rundbogenfenster mit Archivolte, Schlussstein, Kämpfersteinen und Steinbank."""
    p = Piece(name)
    hw = width / 2
    f = 0.08
    r_in, r_out = hw, hw + f
    cz = f + rect_h
    # Pfosten und unterer Rahmen
    p.box("Rahmen", -hw - f, -0.09, 0.0, -hw, 0.02, cz)
    p.box("Rahmen", hw, -0.09, 0.0, hw + f, 0.02, cz)
    p.box("Rahmen", -hw - f, -0.09, 0.0, hw + f, 0.02, f)

    def arch_ring(role_name, r0, r1, y0, y1, a0=0.0, a1=math.pi, segs=segments):
        for i in range(segs):
            t0 = a0 + (a1 - a0) * i / segs
            t1 = a0 + (a1 - a0) * (i + 1) / segs
            prof = [(math.cos(t0) * r1, math.sin(t0) * r1), (math.cos(t1) * r1, math.sin(t1) * r1),
                    (math.cos(t1) * r0, math.sin(t1) * r0), (math.cos(t0) * r0, math.sin(t0) * r0)]
            p.prism(role_name, [(x, cz + z) for (x, z) in prof], "y", y0, y1)

    arch_ring("Rahmen", r_in, r_out, -0.09, 0.02)
    # Archivolte (Steinbogen) mit Stufe
    arch_ring("Akzent", r_out + 0.02, r_out + 0.16, -0.03, 0.0)
    arch_ring("Akzent", r_out, r_out + 0.035, -0.045, -0.02)
    # Faschen seitlich bis zum Bogenansatz, Kämpfersteine
    p.box("Akzent", -hw - f - 0.16, -0.03, 0.0, -hw - f - 0.02, 0.0, cz)
    p.box("Akzent", hw + f + 0.02, -0.03, 0.0, hw + f + 0.16, 0.0, cz)
    for s in (-1, 1):
        x0, x1 = sorted((s * (hw + f - 0.01), s * (hw + f + 0.19)))
        p.box("Akzent", x0, -0.06, cz - 0.10, x1, 0.0, cz)
    # Glas: Rechteck + Halbkreis
    pts = [(-hw, -0.02, f), (hw, -0.02, f)] + [(math.cos(math.pi * i / segments) * r_in, -0.02,
                                                cz + math.sin(math.pi * i / segments) * r_in)
                                               for i in range(segments + 1)]
    p.polygon("Glas", pts, up_hint=Vector((0, -1, 0)))
    # Flügel, Kämpfer und strahlenförmige Sprossen im Bogen
    p.box("Rahmen", -0.025, -0.07, f, 0.025, -0.03, cz)
    p.box("Rahmen", -hw, -0.08, cz - 0.03, hw, -0.03, cz + 0.02)
    p.box("Rahmen", -hw, -0.065, f + rect_h * 0.5, hw, -0.035, f + rect_h * 0.5 + 0.022)
    for a in (math.pi / 4, math.pi / 2, 3 * math.pi / 4):
        p.rod("Rahmen", (0, -0.05, cz + 0.02), (math.cos(a) * r_in, -0.05, cz + math.sin(a) * r_in), 0.012,
              segments=4, smooth=False)
    # Schlussstein (keilförmig)
    ks = [(-0.07, cz + r_out - 0.05), (0.07, cz + r_out - 0.05), (0.10, cz + r_out + 0.20), (-0.10, cz + r_out + 0.20)]
    p.prism("Akzent", ks, "y", -0.07, 0.0)
    sill(p, hw)
    return p.build(bevel=0.005)


def make_shutters(name, window_width=1.0, height=1.66):
    """Klappläden mit schrägen Lamellen, Mittelriegel, Bändern und Feststellern."""
    p = Piece(name)
    hw = window_width / 2 + 0.12
    w = window_width / 2 + 0.02
    for side in (-1, 1):
        x0 = hw if side > 0 else -hw - w
        x1 = hw + w if side > 0 else -hw
        fy0, fy1 = -0.10, -0.05
        p.box("Laden", x0, fy0, 0.0, x1, fy1, 0.07)
        p.box("Laden", x0, fy0, height - 0.07, x1, fy1, height)
        p.box("Laden", x0, fy0, 0.0, x0 + 0.06, fy1, height)
        p.box("Laden", x1 - 0.06, fy0, 0.0, x1, fy1, height)
        p.box("Laden", x0, fy0, height * 0.48, x1, fy1, height * 0.48 + 0.07)   # Mittelriegel
        # schräge Lamellen (um die x-Achse gekippt)
        for (za, zb) in ((0.08, height * 0.48 - 0.01), (height * 0.48 + 0.08, height - 0.08)):
            z = za
            while z < zb - 0.03:
                m = Matrix.Translation(((x0 + x1) / 2, -0.075, z + 0.02)) @ Matrix.Rotation(math.radians(-35), 4, "X")
                p.box_m("Laden", m, (x1 - x0) - 0.11, 0.008, 0.05)
                z += 0.055
        # Bänder und Kloben (Scharniere) an der Fensterseite
        hx = x0 if side > 0 else x1
        for hz in (0.22, height - 0.22):
            xa, xb = sorted((hx, hx + side * 0.30))
            p.box("Metall", xa, -0.112, hz - 0.018, xb, -0.098, hz + 0.018)
            p.cyl("Metall", hz - 0.04, hz + 0.04, 0.014, 0.014, 6, x=hx, y=-0.11)
        # Ladenhalter (Feststeller) unten außen
        fx = x1 + 0.05 if side > 0 else x0 - 0.05
        p.rod("Metall", (fx, 0.0, 0.10), (fx, -0.09, 0.12), 0.01, segments=4)
    return p.build(bevel=0.004)


def make_door(name):
    """Haustür: Pilaster, Gebälk mit Gesims, Oberlicht mit Sprossen, Kassettentür, Beschläge, Stufen."""
    p = Piece(name)
    hw, h = 0.55, 2.2
    # Stufen (Stein)
    p.box("Sockel", -hw - 0.40, -0.62, 0.0, hw + 0.40, 0.02, 0.08)
    p.box("Sockel", -hw - 0.30, -0.42, 0.08, hw + 0.30, 0.02, 0.15)
    # Pilaster links/rechts mit Basis, Schaft mit Kanneluren, Kapitell
    for s in (-1, 1):
        xa, xb = sorted((s * (hw + 0.12), s * (hw + 0.34)))
        p.box("Akzent", xa - 0.02, -0.08, 0.15, xb + 0.02, 0.0, 0.40)            # Basis
        p.box("Akzent", xa, -0.06, 0.40, xb, 0.0, h + 0.40)                     # Schaft
        for k in range(3):                                                        # Kanneluren (Stege)
            gx = xa + (xb - xa) * (k + 0.5) / 3
            p.box("Akzent", gx - 0.018, -0.075, 0.48, gx + 0.018, -0.05, h + 0.30)
        p.box("Akzent", xa - 0.03, -0.09, h + 0.40, xb + 0.03, 0.0, h + 0.52)    # Kapitell
    # Gebälk: Architrav, Fries, Gesims (Oberseite flach)
    p.box("Akzent", -hw - 0.37, -0.08, h + 0.52, hw + 0.37, 0.0, h + 0.62)
    p.box("Akzent", -hw - 0.34, -0.06, h + 0.62, hw + 0.34, 0.0, h + 0.80)
    prof = [(0.02, 0.0), (-0.09, 0.0), (-0.12, 0.03), (-0.16, 0.07), (-0.19, 0.09), (-0.19, 0.13), (0.02, 0.13)]
    p.prism("Akzent", [(y, h + 0.80 + z) for (y, z) in prof], "x", -hw - 0.45, hw + 0.45)
    # Türrahmen und Oberlicht
    p.box("Rahmen", -hw - 0.10, -0.10, 0.15, -hw, 0.02, h + 0.52)
    p.box("Rahmen", hw, -0.10, 0.15, hw + 0.10, 0.02, h + 0.52)
    p.box("Rahmen", -hw - 0.10, -0.10, h + 0.15, hw + 0.10, 0.02, h + 0.21)     # Kämpfer
    p.box("Rahmen", -hw - 0.10, -0.10, h + 0.46, hw + 0.10, 0.02, h + 0.52)
    p.box("Glas", -hw, -0.03, h + 0.21, hw, 0.0, h + 0.46)
    for k in range(1, 4):
        x = -hw + 2 * hw * k / 4
        p.box("Rahmen", x - 0.012, -0.06, h + 0.21, x + 0.012, -0.03, h + 0.46)
    # Türblatt mit sechs erhabenen Kassetten
    p.box("Tuer", -hw, -0.05, 0.15, hw, 0.0, h + 0.15)
    rows = [(0.30, 0.95), (1.08, 1.70), (1.82, h + 0.02)]
    for (za, zb) in rows:
        for (xa, xb) in ((-hw + 0.08, -0.04), (0.04, hw - 0.08)):
            p.box("Tuer", xa - 0.015, -0.062, za - 0.015, xb + 0.015, -0.05, zb + 0.015)   # Profilleiste
            p.panel("Tuer", xa, xb, za, zb, -0.062, -0.085, 0.045)
    # Beschläge
    p.box("Metall", hw - 0.17, -0.075, 0.95, hw - 0.11, -0.05, 1.25)               # Langschild
    p.rod("Metall", (hw - 0.14, -0.075, 1.15), (hw - 0.14, -0.13, 1.15), 0.02, segments=8)
    p.ball("Metall", hw - 0.14, -0.14, 1.15, 0.034, subdiv=1)                        # Knauf
    p.box("Metall", -0.16, -0.075, 0.98, 0.16, -0.05, 1.03)                         # Briefschlitz
    p.box("Metall", -hw + 0.03, -0.065, 0.17, hw - 0.03, -0.05, 0.30)               # Trittblech
    p.box("Schild", -0.09, -0.04, h + 0.64, 0.09, -0.065, h + 0.76)                 # Hausnummer
    return p.build(bevel=0.005)


def make_chimney(name):
    """Backsteinschornstein mit Kragsteinen, Abdeckplatte, zwei Rauchrohren mit Hut und Blech am Fuß.
    Rauch im Spiel steigt bei (0, 2.32, 0) auf (main.cpp: kChimneySmokeHeight)."""
    p = Piece(name)
    p.box("Schornstein", -0.30, -0.24, 0.0, 0.30, 0.24, 1.55)
    p.box("Metall", -0.36, -0.30, 0.0, 0.36, 0.30, 0.42)                    # Blechverwahrung
    p.box("Schornstein", -0.34, -0.28, 1.36, 0.34, 0.28, 1.46)              # Kragschicht 1
    p.box("Schornstein", -0.37, -0.31, 1.46, 0.37, 0.31, 1.56)              # Kragschicht 2
    p.box("Akzent", -0.41, -0.35, 1.56, 0.41, 0.35, 1.66)                   # Abdeckplatte
    for x in (-0.15, 0.15):
        p.lathe("Metall", [(0.085, 1.66), (0.085, 1.72), (0.07, 1.74), (0.065, 2.02), (0.075, 2.04),
                           (0.075, 2.07), (0.0, 2.07)], segments=10, x=x)
        for a in range(3):                                                  # Stützen des Huts
            ang = a * 2 * math.pi / 3
            p.rod("Metall", (x + math.cos(ang) * 0.06, math.sin(ang) * 0.06, 2.06),
                  (x + math.cos(ang) * 0.06, math.sin(ang) * 0.06, 2.17), 0.008, segments=4)
        p.lathe("Metall", [(0.0, 2.15), (0.15, 2.17), (0.15, 2.19), (0.0, 2.29)], segments=10, x=x)
    return p.build(bevel=0.006)


def fir_sprig(p, origin, direction, length, width, droop=0.25, segs=4, rnd=None, role_a="Laub", role_b="Laub2"):
    """Nadelzweig: Mittelrippe als dünner Stiel + gefaltete Nadelfläche (Kamm nach oben)."""
    origin = Vector(origin)
    d = Vector(direction).normalized()
    side = d.cross(UP)
    if side.length < 1e-4:
        side = Vector((1, 0, 0))
    side.normalize()
    centre, left, right = [], [], []
    for i in range(segs + 1):
        s = i / segs
        pos = origin + d * (length * s) - UP * (droop * length * s * s)
        w = width * (0.35 + 0.65 * math.sin(math.pi * min(1.0, 0.25 + 0.85 * s))) * (1.0 - 0.55 * s)
        jitter = (rnd.uniform(-0.15, 0.15) * w) if rnd else 0.0
        centre.append(pos + UP * (0.04 * w))
        left.append(pos - side * (w * 0.5 + jitter) - UP * (w * 0.32))
        right.append(pos + side * (w * 0.5 - jitter) - UP * (w * 0.32))
    split = max(1, int(segs * 0.7))
    for (a, b, r_name) in ((0, split, role_a), (split, segs, role_b)):
        p.sheet(r_name, [[left[i], centre[i]] for i in range(a, b + 1)])
        p.sheet(r_name, [[centre[i], right[i]] for i in range(a, b + 1)])
    return centre


def make_flowerbox(name):
    """Winterkasten: Holzkasten mit Konsolen, gefüllt mit Tannengrün, Zapfen und roten Beeren."""
    p = Piece(name)
    rnd = random.Random(7)
    # Kasten aus Brettern
    p.box("Kasten", -0.62, -0.26, 0.0, 0.62, -0.01, 0.03)
    p.box("Kasten", -0.62, -0.26, 0.0, 0.62, -0.23, 0.22)
    p.box("Kasten", -0.62, -0.04, 0.0, 0.62, -0.01, 0.22)
    p.box("Kasten", -0.62, -0.26, 0.0, -0.59, -0.01, 0.22)
    p.box("Kasten", 0.59, -0.26, 0.0, 0.62, -0.01, 0.22)
    p.box("Kasten", -0.63, -0.275, 0.205, 0.63, -0.225, 0.235)          # Abschlussleiste
    for x in (-0.31, 0.0, 0.31):                                          # Fugen der Frontbretter
        p.box("Kasten", x - 0.004, -0.268, 0.02, x + 0.004, -0.255, 0.20)
    for x in (-0.42, 0.42):                                               # Winkelkonsolen
        p.prism("Metall", [(-0.0, 0.0), (-0.22, 0.0), (-0.22, -0.025), (-0.03, -0.20), (0.0, -0.20)], "x",
                x - 0.012, x + 0.012)
    p.box("Stamm", -0.58, -0.22, 0.17, 0.58, -0.05, 0.20)               # Erde
    # Tannenzweige, fächerförmig nach außen und oben
    for i in range(16):
        x = -0.54 + 1.08 * i / 15 + rnd.uniform(-0.03, 0.03)
        a = rnd.uniform(-0.9, 0.9)
        d = Vector((math.sin(a) * 0.5, -0.45 - rnd.uniform(0, 0.5), 0.75 + rnd.uniform(0, 0.4)))
        fir_sprig(p, (x, -0.14, 0.19), d, rnd.uniform(0.30, 0.42), rnd.uniform(0.12, 0.17), droop=0.45, segs=3, rnd=rnd)
    # Zapfen (Schuppen als gestufter Drehkörper)
    for (x, z) in ((-0.30, 0.25), (0.12, 0.27), (0.40, 0.24)):
        prof = [(0.0, 0.0)]
        for k in range(6):
            zz = 0.012 * k
            prof += [(0.022 + 0.006 * math.sin(k * 1.1), zz), (0.015, zz + 0.006)]
        prof += [(0.0, 0.08)]
        m_x, m_z = x, z
        p.lathe("Stamm", [(r, m_z + zz - 0.04) for (r, zz) in prof], segments=7, x=m_x, y=-0.20)
    # Beerenbüschel (Ilex)
    for (x, z) in ((-0.12, 0.27), (0.27, 0.28), (-0.45, 0.26)):
        for k in range(5):
            p.ball("Bluete", x + rnd.uniform(-0.03, 0.03), -0.22 + rnd.uniform(-0.02, 0.02), z + rnd.uniform(-0.01, 0.03),
                   0.016, subdiv=1)
    return p.build(bevel=0.0)


def make_shopfront(name):
    """Ladenfront: Pilaster, Brüstungsfelder, Sprossen, Oberlichter, Ladenschild mit Gesims."""
    p = Piece(name)
    hw, h = 1.2, 2.5
    for s in (-1, 1):                                                     # Pilaster
        xa, xb = sorted((s * hw, s * (hw + 0.16)))
        p.box("Rahmen", xa, -0.13, 0.0, xb, 0.02, h + 0.1)
        p.box("Rahmen", xa - 0.02, -0.15, 0.0, xb + 0.02, 0.02, 0.18)
        p.box("Rahmen", xa - 0.02, -0.16, h - 0.05, xb + 0.02, 0.02, h + 0.1)
    p.box("Sockel", -hw, -0.10, 0.0, hw, 0.02, 0.48)                     # Brüstung
    for (xa, xb) in ((-hw + 0.08, -0.06), (0.06, hw - 0.08)):
        p.panel("Sockel", xa, xb, 0.08, 0.40, -0.10, -0.125, 0.04)
    prof = [(0.02, 0.0), (-0.14, 0.0), (-0.14, 0.03), (-0.11, 0.06), (0.02, 0.06)]   # Sohlbank mit Schräge
    p.prism("Rahmen", [(y, 0.46 + z) for (y, z) in prof], "x", -hw, hw)
    p.box("Glas", -hw, -0.03, 0.52, hw, 0.0, h)
    p.box("Rahmen", -0.035, -0.09, 0.52, 0.035, -0.03, h)               # Mittelpfosten
    p.box("Rahmen", -hw, -0.09, h - 0.58, hw, -0.03, h - 0.52)          # Kämpfer
    for x in (-hw * 0.5, hw * 0.5):                                       # Sprossen im Oberlicht
        p.box("Rahmen", x - 0.015, -0.07, h - 0.52, x + 0.015, -0.035, h)
    # Ladenschild mit Rahmen und kleinem Gesims oben
    p.box("Schild", -hw - 0.05, -0.15, h + 0.12, hw + 0.05, 0.02, h + 0.56)
    p.box("Rahmen", -hw - 0.09, -0.17, h + 0.08, hw + 0.09, 0.02, h + 0.12)
    prof = [(0.02, 0.0), (-0.17, 0.0), (-0.21, 0.04), (-0.22, 0.08), (0.02, 0.08)]
    p.prism("Rahmen", [(y, h + 0.56 + z) for (y, z) in prof], "x", -hw - 0.12, hw + 0.12)
    return p.build(bevel=0.006)


def make_awning(name, width=2.6):
    """Markise mit gebogenen Ausfallarmen und gewelltem Volant (Bogenkante)."""
    p = Piece(name)
    hw = width / 2
    depth, drop = 1.1, 0.45
    stripes = 8
    sw = width / stripes
    rows_n = 4
    for i in range(stripes):
        x0 = -hw + i * sw
        r_name = "Markise" if i % 2 == 0 else "Markise2"
        # Bahn leicht durchhängend (Stoff)
        rows = []
        for k in range(rows_n + 1):
            t = k / rows_n
            sag = math.sin(math.pi * t) * 0.03
            rows.append([(x0, -depth * t, -drop * t - sag), (x0 + sw, -depth * t, -drop * t - sag)])
        p.sheet(r_name, rows, up_hint=UP, smooth=True)
        # Volant mit Bogenkante
        pts = [(x0, -depth - 0.002, -drop), (x0 + sw, -depth - 0.002, -drop)]
        arc = []
        for k in range(7):
            a = math.pi * k / 6
            arc.append((x0 + sw * (1 - k / 6), -depth - 0.002, -drop - 0.16 - math.sin(a) * 0.07))
        p.polygon(r_name, pts + arc, up_hint=Vector((0, -1, 0)))
    p.box("Metall", -hw - 0.04, -0.09, -0.09, hw + 0.04, 0.0, 0.03)     # Kasten an der Wand
    p.rod("Metall", (-hw, -depth, -drop), (hw, -depth, -drop), 0.018, segments=6)   # Fallstange
    for s in (-1, 1):                                                     # Gelenkarme
        x = s * (hw - 0.15)
        p.tube("Metall", [(x, 0.0, -0.40), (x, -depth * 0.45, -0.38), (x, -depth * 0.9, -drop - 0.02),
                          (x, -depth, -drop)], [0.016, 0.014, 0.014, 0.014], sides=5)
    obj = p.build(bevel=0.0)
    mod = obj.modifiers.new("Solid", "SOLIDIFY")
    mod.thickness = 0.02
    return obj


def make_balcony(name, width=2.6, depth=1.0):
    """Balkon: profilierte Steinplatte, Volutenkonsolen, schmiedeeisernes Geländer."""
    p = Piece(name)
    hw = width / 2
    prof = [(0.02, 0.0), (-depth, 0.0), (-depth - 0.03, -0.03), (-depth - 0.03, -0.09), (-depth, -0.12),
            (-depth + 0.05, -0.17), (0.02, -0.17)]
    p.prism("Akzent", prof, "x", -hw, hw)
    for side in (-1, 1):                                                  # Volutenkonsolen
        x = side * (hw - 0.32)
        kon = [(0.02, -0.17), (-depth * 0.78, -0.17), (-depth * 0.78, -0.24), (-depth * 0.55, -0.27),
               (-depth * 0.35, -0.36), (-0.16, -0.50), (-0.06, -0.62), (0.02, -0.64)]
        p.prism("Akzent", kon, "x", x - 0.07, x + 0.07)
    h = 1.0
    y_f = -depth + 0.06
    p.box("Metall", -hw + 0.03, y_f - 0.03, h - 0.04, hw - 0.03, y_f + 0.03, h)     # Handlauf vorne
    for s in (-1, 1):
        xa, xb = sorted((s * (hw - 0.03), s * (hw - 0.09)))
        p.box("Metall", xa, y_f - 0.03, h - 0.04, xb, 0.0, h)                         # Handlauf seitlich
        p.box("Metall", xa, y_f, 0.0, xb, 0.0, 0.035)                                 # Fußleiste seitlich
    p.box("Metall", -hw + 0.03, y_f - 0.02, 0.0, hw - 0.03, y_f + 0.02, 0.035)
    p.box("Metall", -hw + 0.03, y_f - 0.015, 0.80, hw - 0.03, y_f + 0.015, 0.83)    # Zierband oben
    p.box("Metall", -hw + 0.03, y_f - 0.015, 0.12, hw - 0.03, y_f + 0.015, 0.15)    # Zierband unten
    x = -hw + 0.12
    k = 0
    while x <= hw - 0.1:                                                  # Stäbe, dazwischen Ringe
        p.box("Metall", x - 0.01, y_f - 0.01, 0.035, x + 0.01, y_f + 0.01, h - 0.04)
        if k % 2 == 0 and x + 0.12 < hw - 0.05:
            cx = x + 0.06
            ring = [(cx + math.cos(a) * 0.045, y_f, 0.475 + math.sin(a) * 0.12)
                    for a in [2 * math.pi * i / 10 for i in range(11)]]
            p.tube("Metall", ring, [0.008] * len(ring), sides=4, tip=False)
        x += 0.12
        k += 1
    for s in (-1, 1):                                                     # Seitenstäbe
        xx = s * (hw - 0.06)
        for y in [y_f + (0.0 - y_f) * t for t in (0.33, 0.66)]:
            p.box("Metall", xx - 0.01, y - 0.01, 0.035, xx + 0.01, y + 0.01, h - 0.04)
    return p.build(bevel=0.003)


def make_street_lamp(name):
    """Gusseiserne Altstadtlaterne. Lichtpunkt im Spiel: (0, 3.72, 0) – main.cpp kLampLightHeight."""
    p = Piece(name)
    base = [(0.21, 0.0), (0.21, 0.05), (0.19, 0.07), (0.19, 0.11), (0.16, 0.14), (0.145, 0.18), (0.13, 0.42),
            (0.115, 0.46), (0.14, 0.50), (0.14, 0.55), (0.10, 0.60), (0.075, 0.66), (0.07, 0.70), (0.09, 0.73),
            (0.09, 0.76), (0.062, 0.80), (0.055, 3.10), (0.075, 3.14), (0.075, 3.18), (0.10, 3.24), (0.12, 3.30),
            (0.12, 3.34), (0.0, 3.34)]
    p.lathe("Metall", base, segments=12)
    for k in range(8):                                                    # Rippen am Sockel
        a = 2 * math.pi * k / 8
        p.rod("Metall", (math.cos(a) * 0.14, math.sin(a) * 0.14, 0.17), (math.cos(a) * 0.125, math.sin(a) * 0.125, 0.43),
              0.014, segments=4, smooth=False)
    p.lathe("Metall", [(0.07, 1.40), (0.08, 1.42), (0.08, 1.46), (0.07, 1.48)], segments=12)   # Zierring
    for k in range(4):                                                    # Schnörkel unter der Laterne
        a = math.pi / 4 + k * math.pi / 2
        c, s = math.cos(a), math.sin(a)
        pts = []
        for i in range(9):
            t = i / 8
            r = 0.06 + 0.13 * t
            z = 2.92 + 0.34 * t - 0.10 * math.sin(math.pi * t)
            pts.append((c * r, s * r, z))
        curl = [(c * (0.19 + 0.035 * math.cos(b)), s * (0.19 + 0.035 * math.cos(b)), 3.26 - 0.035 + 0.035 * math.sin(b))
                for b in (0.6, 1.6, 2.6, 3.6)]
        p.tube("Metall", pts + curl, [0.014] * (len(pts) + len(curl)), sides=4)
    # Laternenkopf: sechseckiges, nach oben weiter werdendes Glas mit Stegen
    p.cyl("Metall", 3.34, 3.42, 0.14, 0.17, 6, rot=math.pi / 6)
    p.cyl("Leuchte", 3.42, 3.98, 0.15, 0.22, 6, rot=math.pi / 6)
    for k in range(6):
        a = math.pi / 6 + k * math.pi / 3
        p.rod("Metall", (math.cos(a) * 0.155, math.sin(a) * 0.155, 3.42),
              (math.cos(a) * 0.226, math.sin(a) * 0.226, 3.98), 0.014, segments=4, smooth=False)
    p.cyl("Metall", 3.97, 4.03, 0.25, 0.25, 6, rot=math.pi / 6)                       # Dachkranz
    p.lathe("Metall", [(0.25, 4.03), (0.20, 4.10), (0.10, 4.22), (0.045, 4.30), (0.0, 4.31)], segments=6,
            rot=math.pi / 6, smooth=False)                                              # Dach
    p.lathe("Metall", [(0.0, 4.30), (0.035, 4.32), (0.045, 4.36), (0.03, 4.40), (0.012, 4.43), (0.006, 4.52),
                       (0.0, 4.53)], segments=8)                                        # Knauf mit Spitze
    return p.build(bevel=0.004)


def make_icicles(name, seed, width=1.2):
    """Eiszapfen-Reihe für Dachkanten: Eiswulst oben, darunter Zapfen verschiedener Länge."""
    rnd = random.Random(seed)
    p = Piece(name)
    hw = width / 2
    ridge = [(-hw + i * width / 8, -0.01, -0.015 + rnd.uniform(-0.004, 0.004)) for i in range(9)]
    p.tube("Eis", ridge, [0.022 + rnd.uniform(-0.004, 0.006) for _ in ridge], sides=6, tip=False)
    x = -hw + rnd.uniform(0.02, 0.08)
    while x < hw - 0.03:
        length = rnd.choice((0.06, 0.09, 0.12, 0.18, 0.25, 0.32, 0.42)) * rnd.uniform(0.8, 1.15)
        r = 0.012 + length * 0.07 + rnd.uniform(0, 0.006)
        pts, radii = [], []
        steps = 5
        for i in range(steps + 1):
            t = i / steps
            pts.append((x + rnd.uniform(-0.004, 0.004), -0.012 + rnd.uniform(-0.004, 0.004), -0.02 - length * t))
            radii.append(r * (1.0 - 0.9 * t) * (1.0 + 0.15 * math.sin(t * 9 + x * 13)))
        p.tube("Eis", pts, radii, sides=6)
        x += rnd.uniform(0.05, 0.16)
    return p.build(bevel=0.0)


# ===========================================================================
# Natur (Winter): kahle Laubbäume aus echten Ästen, Fichten aus Nadelzweigen
# ===========================================================================
def grow(p, rnd, start, direction, length, radius, level, cfg):
    """Ein Ast: gebogenes, sich verjüngendes Rohr, verzweigt sich rekursiv."""
    nseg = cfg["segs"][level]
    sides = cfg["sides"][level]
    pts = [Vector(start)]
    rads = [max(radius, cfg["min_r"][level])]
    d = Vector(direction).normalized()
    step = length / nseg
    for i in range(nseg):
        jitter = Vector((rnd.uniform(-1, 1), rnd.uniform(-1, 1), rnd.uniform(-1, 1))) * cfg["wobble"]
        d = (d + jitter + UP * cfg["up"][level]).normalized()
        if cfg.get("gravity"):
            d = (d - UP * cfg["gravity"][level] * (i / nseg)).normalized()
        pts.append(pts[-1] + d * step)
        t = (i + 1) / nseg
        rads.append(max(radius * (1.0 - t * (1.0 - cfg["taper"])), cfg["min_r"][level]))
    p.tube("Stamm", pts, rads, sides)
    if level + 1 >= len(cfg["segs"]):
        return
    n = cfg["children"][level]
    base_az = rnd.uniform(0, 2 * math.pi)
    st = cfg["start"][level]
    for k in range(n):
        t = st + (1.0 - st) * min(0.98, (k + rnd.uniform(0.1, 0.9)) / n)
        idx = t * nseg
        i0 = min(int(idx), nseg - 1)
        f = idx - i0
        pos = pts[i0].lerp(pts[i0 + 1], f)
        r_here = rads[i0] * (1 - f) + rads[i0 + 1] * f
        parent = (pts[i0 + 1] - pts[i0]).normalized()
        perp = parent.orthogonal().normalized()
        az = base_az + k * 2.39996 + rnd.uniform(-0.35, 0.35)
        axis = Matrix.Rotation(az, 3, parent) @ perp
        ang = math.radians(rnd.uniform(*cfg["angle"][level]))
        child = Matrix.Rotation(ang, 3, axis) @ parent
        child_len = length * cfg["len"][level] * (1.15 - 0.45 * t) * rnd.uniform(0.85, 1.1)
        grow(p, rnd, pos - parent * r_here * 0.3, child, child_len, r_here * cfg["rad"][level], level + 1, cfg)


def roots(p, rnd, r0, count=5):
    for k in range(count):
        a = 2 * math.pi * k / count + rnd.uniform(-0.3, 0.3)
        c, s = math.cos(a), math.sin(a)
        pts = [(c * r0 * 0.3, s * r0 * 0.3, 0.38), (c * r0 * 0.9, s * r0 * 0.9, 0.12), (c * r0 * 1.8, s * r0 * 1.8, -0.02)]
        p.tube("Stamm", pts, [r0 * 0.55, r0 * 0.45, r0 * 0.2], sides=5)


CFG_LINDEN = dict(segs=[6, 5, 4, 3, 2], sides=[10, 7, 5, 4, 3], children=[7, 4, 4, 3, 0],
                  start=[0.45, 0.25, 0.22, 0.30], angle=[(30, 55), (28, 48), (30, 55), (35, 60)],
                  len=[0.75, 0.62, 0.62, 0.58], rad=[0.58, 0.58, 0.6, 0.62],
                  up=[0.02, 0.07, 0.05, 0.03, 0.02], wobble=0.12, taper=0.42,
                  min_r=[0.05, 0.03, 0.018, 0.012, 0.009])

CFG_OAK = dict(segs=[5, 5, 4, 3, 2], sides=[10, 7, 5, 4, 3], children=[5, 4, 4, 3, 0],
               start=[0.42, 0.22, 0.2, 0.28], angle=[(45, 70), (35, 60), (30, 60), (35, 65)],
               len=[0.68, 0.62, 0.6, 0.55], rad=[0.62, 0.58, 0.6, 0.62],
               up=[0.0, 0.03, 0.03, 0.02, 0.02], wobble=0.22, taper=0.40,
               min_r=[0.06, 0.03, 0.018, 0.012, 0.009], gravity=[0.0, 0.10, 0.06, 0.0, 0.0])

CFG_POPLAR = dict(segs=[8, 4, 2], sides=[9, 5, 3], children=[18, 4, 0],
                  start=[0.14, 0.3], angle=[(12, 24), (15, 30)], len=[0.30, 0.55], rad=[0.42, 0.55],
                  up=[0.0, 0.22, 0.15], wobble=0.07, taper=0.12, min_r=[0.04, 0.016, 0.009])

CFG_SHRUB = dict(segs=[4, 3, 2], sides=[5, 4, 3], children=[3, 2, 0], start=[0.35, 0.4],
                 angle=[(25, 45), (25, 50)], len=[0.55, 0.55], rad=[0.7, 0.7],
                 up=[0.05, 0.03, 0.02], wobble=0.18, taper=0.35, min_r=[0.012, 0.009, 0.007],
                 gravity=[0.25, 0.15, 0.0])


def make_bare_tree(name, seed, cfg, trunk_len, trunk_r):
    rnd = random.Random(seed)
    p = Piece(name)
    roots(p, rnd, trunk_r)
    grow(p, rnd, (0, 0, 0), (rnd.uniform(-0.05, 0.05), rnd.uniform(-0.05, 0.05), 1.0), trunk_len, trunk_r, 0, cfg)
    return p.build(bevel=0.0)


def make_spruce(name, seed, height=5.2, spread=1.65, whorl_step=0.30):
    """Fichte: Stamm, Astquirle mit hängenden Nadelzweigen, nach oben kürzer; Seitenzweige füllen."""
    rnd = random.Random(seed)
    p = Piece(name)
    p.tube("Stamm", [(0, 0, -0.05), (0, 0, height * 0.5), (0, 0, height)], [0.15, 0.09, 0.02], sides=8)
    roots(p, rnd, 0.13, 4)
    z = 0.55
    whorl = 0
    while z < height - 0.35:
        rel = (z - 0.55) / (height - 0.9)
        length = spread * (1.0 - rel) ** 0.9 + 0.22
        count = 6 if rel < 0.5 else 5
        base_az = whorl * 0.9 + rnd.uniform(0, 0.6)
        for k in range(count):
            az = base_az + 2 * math.pi * k / count + rnd.uniform(-0.25, 0.25)
            d = Vector((math.cos(az), math.sin(az), 0.18 + 0.25 * rel))
            ln = length * rnd.uniform(0.85, 1.1)
            origin = Vector((0, 0, z + rnd.uniform(-0.05, 0.05)))
            # Ast (Stiel)
            end = origin + d.normalized() * ln - UP * (0.18 * ln)
            mid = origin + d.normalized() * ln * 0.5 - UP * (0.02 * ln)
            p.tube("Stamm", [origin, mid, end], [0.03, 0.02, 0.008], sides=4)
            # Hauptzweig mit Nadeln
            fir_sprig(p, origin + UP * 0.03, d, ln * 1.05, 0.30 + 0.30 * (1 - rel), droop=0.32, segs=5, rnd=rnd)
            # Seitenzweige (zweite Lage, etwas tiefer und gedreht)
            for side in (-1, 1):
                t = rnd.uniform(0.35, 0.6)
                o2 = origin + d.normalized() * ln * t - UP * (0.06 + 0.05 * t)
                d2 = Matrix.Rotation(side * rnd.uniform(0.5, 0.8), 3, "Z") @ d
                fir_sprig(p, o2, d2, ln * 0.45, 0.20 + 0.15 * (1 - rel), droop=0.4, segs=3, rnd=rnd)
        z += whorl_step * (1.0 - 0.25 * rel)
        whorl += 1
    # Spitze: Leittrieb mit kleinen Zweigen
    for k in range(4):
        az = k * math.pi / 2 + 0.4
        fir_sprig(p, (0, 0, height - 0.35), (math.cos(az), math.sin(az), 0.9), 0.32, 0.12, droop=0.1, segs=3, rnd=rnd)
    fir_sprig(p, (0, 0, height - 0.1), (0.02, 0.0, 1.0), 0.35, 0.08, droop=0.0, segs=2, rnd=rnd,
              role_a="Laub2", role_b="Laub2")
    return p.build(bevel=0.0)


def make_evergreen_bush(name, seed):
    """Immergrüner Strauch (Eibe/Wacholder): Nadelzweige fächern vom Boden kuppelförmig auf."""
    rnd = random.Random(seed)
    p = Piece(name)
    # Kuppel aus Zweigen: innen steil und hoch angesetzt, außen flach und tief
    for i in range(48):
        az = i * 2.39996 + rnd.uniform(-0.2, 0.2)
        ring = (i % 12) / 11.0
        el = math.radians(8 + 72 * ring ** 0.9 + rnd.uniform(-6, 6))
        d = Vector((math.cos(az) * math.cos(el), math.sin(az) * math.cos(el), math.sin(el)))
        start = Vector((math.cos(az) * 0.12 * (1 - ring), math.sin(az) * 0.12 * (1 - ring), 0.06 + 0.45 * ring))
        ln = rnd.uniform(0.6, 0.85) * (1.0 - 0.3 * ring)
        p.tube("Stamm", [start - UP * 0.4 * ring, start + d * ln * 0.5], [0.025, 0.008], sides=4)
        fir_sprig(p, start, d, ln, rnd.uniform(0.30, 0.44), droop=0.22, segs=4, rnd=rnd)
    return p.build(bevel=0.0)


def make_berry_bush(name, seed):
    """Kahler Strauch mit roten Hagebutten: bogige Triebe vom Boden, feine Verzweigung."""
    rnd = random.Random(seed)
    p = Piece(name)
    tips = []
    for k in range(9):
        az = 2 * math.pi * k / 9 + rnd.uniform(-0.3, 0.3)
        d = (math.cos(az) * 0.55, math.sin(az) * 0.55, 1.0)
        grow(p, rnd, (math.cos(az) * 0.05, math.sin(az) * 0.05, 0.0), d, rnd.uniform(0.9, 1.3), 0.025, 0, CFG_SHRUB)
        tips.append(az)
    for i in range(34):
        az = rnd.uniform(0, 2 * math.pi)
        r = rnd.uniform(0.25, 0.7)
        z = rnd.uniform(0.45, 1.15) - 0.25 * r
        p.ball("Bluete", math.cos(az) * r, math.sin(az) * r, z, 0.024, subdiv=1, sz=1.25)
    return p.build(bevel=0.0)


def make_ivy(name, seed):
    """Efeu (immergrün): verzweigte Ranken an der Wand mit dreilappigen Blättern."""
    rnd = random.Random(seed)
    p = Piece(name)
    # Ranken
    for v in range(3):
        x = rnd.uniform(-0.2, 0.2)
        z = 0.0
        pts = []
        for i in range(7):
            pts.append((x, -0.012, z))
            x += rnd.uniform(-0.09, 0.09)
            z += rnd.uniform(0.07, 0.12)
        p.tube("Stamm", pts, [0.009] * len(pts), sides=3, tip=False)
    # Blätter
    leaf = [(0.0, -0.10), (0.045, -0.02), (0.10, 0.02), (0.05, 0.05), (0.04, 0.11), (0.0, 0.07), (-0.04, 0.11),
            (-0.05, 0.05), (-0.10, 0.02), (-0.045, -0.02)]
    for i in range(40):
        cx, cz = rnd.uniform(-0.34, 0.34), rnd.uniform(0.0, 0.66)
        s = rnd.uniform(0.45, 0.75)
        a = rnd.uniform(-0.6, 0.6)
        tilt = rnd.uniform(0.35, 0.7)                   # Blatt neigt sich nach oben aus der Wand
        y0 = -rnd.uniform(0.02, 0.07)
        pts = []
        for (lx, lz) in leaf:
            rx = (lx * math.cos(a) - lz * math.sin(a)) * s
            rz = (lx * math.sin(a) + lz * math.cos(a)) * s
            pts.append((cx + rx, y0 - max(rz, -0.02) * tilt * 0.6, cz + rz * math.cos(tilt)))
        p.polygon("Ranke" if i % 3 else "Ranke2", pts, up_hint=Vector((0, -1, 0.4)))
    return p.build(bevel=0.0)


# ===========================================================================
# Alles bauen und exportieren
# ===========================================================================
make_window("window_tall")
make_window("window_small", width=0.8, height=1.1, leaves=1)
make_arch_window("window_arch")
make_shutters("shutters_tall")
make_door("door_main")
make_chimney("chimney")
make_flowerbox("flowerbox")
make_shopfront("shopfront")
make_awning("awning")
make_balcony("balcony")
make_street_lamp("street_lamp")
make_icicles("icicles", 11)
make_icicles("icicles_b", 23)

make_bare_tree("tree_round", 1, CFG_LINDEN, 2.9, 0.18)
make_bare_tree("tree_round_b", 5, CFG_OAK, 2.3, 0.21)
make_bare_tree("tree_poplar", 2, CFG_POPLAR, 6.2, 0.16)
make_spruce("tree_conifer", 3)
make_spruce("tree_fir", 9, height=7.0, spread=2.1, whorl_step=0.32)
make_evergreen_bush("bush", 4)
make_berry_bush("bush_berry", 8)
make_ivy("ivy_patch", 6)

# Garten-Anbauten (eigene Datei, nutzt den Baukasten oben)
import os
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "garden_kit.py"), encoding="utf-8").read())
# Fahrzeuge (eigene Datei)
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "vehicle_shapes.py"), encoding="utf-8").read())
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "vehicle_kit.py"), encoding="utf-8").read())
# aufklappbare Autotüren (Leute steigen ein/aus)
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "car_door_kit.py"), encoding="utf-8").read())
# Ampeln und Verkehrsschilder (eigene Datei)
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "traffic_kit.py"), encoding="utf-8").read())

# Nahverkehr: Straßenbahn usw. (eigene Datei)
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "transit_kit.py"), encoding="utf-8").read())

bpy.ops.export_scene.gltf(
    filepath=OUT,
    export_format="GLB",
    export_apply=True,       # Fasen/Verdickung anwenden
    export_yup=True,         # Spiel: y nach oben
    export_materials="EXPORT",
)
print("TT_KIT_OK", OUT)
