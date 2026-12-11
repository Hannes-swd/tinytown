# TinyTown: Leute im Winter.
# Grundkörper: "Universal Base Characters" von Quaternius (CC0, assets/external/ubc), Mann + Frau mit Skelett.
# Hier wird daraus Winterkleidung gebaut: die Körperoberfläche wird nach Bereichen gefärbt (Rollen) und
# nach außen gedrückt (Mantel dicker als Hose), an den Rändern entstehen kleine Wände (Ärmel-/Saumkante).
# Lange Mäntel bekommen einen Rock-Teil, Mützen/Frisuren und Tüte/Schaufel sind eigene Modelle.
# Alle Teile hängen am selben Skelett. Bewegungen rechnet das Spiel selbst (src/game/People.cpp).
#
# Aufruf: blender --background --python tools/blender/people_kit.py
# Ausgabe: assets/kit/tt_people.glb
#
# Materialnamen = Rollen (siehe peopleRole in src/main.cpp):
#   Haut, Haar, Augen, Mantel, Besatz, Hose, Schuhe, Muetze, Schal, Handschuh, Tasche, Stiel, Blatt

import bpy
import bmesh
import math
import os
import sys
import traceback
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SRC = os.path.join(ROOT, "assets", "external", "ubc", "Universal Base Characters[Standard]", "Base Characters",
                   "Godot - UE")
OUT = os.path.join(ROOT, "assets", "kit", "tt_people.glb")
LOG = os.path.join(ROOT, "assets", "kit", "tt_people_log.txt")

ROLES = ["Haut", "Haar", "Augen", "Mantel", "Besatz", "Hose", "Schuhe", "Muetze", "Schal", "Handschuh",
         "Tasche", "Stiel", "Blatt"]
log = []


def material(name):
    m = bpy.data.materials.get(name)
    if m is None:
        m = bpy.data.materials.new(name)
    return m


def smoothstep(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a)))
    return t * t * (3 - 2 * t)


class Body:
    """Ein importierter Körper mit Skelett und den wichtigen Höhen (Blender: z oben, -y vorn, +x links)."""

    def __init__(self, tag, file):
        before = set(bpy.data.objects)
        bpy.ops.import_scene.gltf(filepath=os.path.join(SRC, file))
        new = [o for o in bpy.data.objects if o not in before]
        self.tag = tag
        self.arm = [o for o in new if o.type == 'ARMATURE'][0]
        self.arm.name = tag
        self.arm.data.name = tag
        meshes = [o for o in new if o.type == 'MESH']
        self.body = max(meshes, key=lambda o: len(o.data.vertices))
        self.extras = [o for o in meshes if o is not self.body and len(o.vertex_groups) > 0]  # Augen, Brauen
        for o in meshes:
            if o is not self.body and o not in self.extras:
                bpy.data.objects.remove(o, do_unlink=True)  # Hilfskugel
        b = self.arm.data.bones
        h = lambda n: self.arm.matrix_world @ b[n].head_local
        self.hand_x = abs(h("hand_l").x)
        self.shoulder_x = abs(h("upperarm_l").x)
        self.arm_z = h("upperarm_l").z
        self.neck_z = h("neck_01").z
        self.head = h("Head")
        self.pelvis_z = h("pelvis").z
        self.knee_z = h("calf_l").z
        self.ankle_z = h("foot_l").z
        self.chest_z = h("spine_03").z
        zs = [(self.body.matrix_world @ v.co).z for v in self.body.data.vertices]
        self.top = max(zs)
        self.brow = self.top - 0.115
        self.left_is_x = h("thigh_l").x > 0
        # Körper vereinfachen (für viele Leute gleichzeitig)
        bpy.context.view_layer.objects.active = self.body
        mod = self.body.modifiers.new("dec", 'DECIMATE')
        mod.ratio = 0.42
        bpy.ops.object.modifier_move_to_index(modifier="dec", index=0)
        bpy.ops.object.modifier_apply(modifier="dec")
        me = self.body.data
        if me.has_custom_normals:
            bpy.ops.mesh.customdata_custom_splitnormals_clear()
        log.append("%s: %d Ecken nach Vereinfachung, Kopf oben %.2f, Hals %.2f, Becken %.2f, Knie %.2f" %
                   (tag, len(me.vertices), self.top, self.neck_z, self.pelvis_z, self.knee_z))


def bisect(bm, co, no):
    """Schnitt durch das Netz: Kleidungsränder werden gerade statt zackig (Gewichte werden mit geteilt)."""
    geom = bm.verts[:] + bm.edges[:] + bm.faces[:]
    bmesh.ops.bisect_plane(bm, geom=geom, plane_co=Vector(co), plane_no=Vector(no), dist=0.0005)


def group_index(obj, name):
    g = obj.vertex_groups.get(name)
    return g.index if g else None


def dress(body, name, spec):
    """Kopie des Körpers, eingefärbt und aufgepolstert nach spec."""
    src = body.body
    obj = src.copy()
    obj.data = src.data.copy()
    obj.name = name
    obj.data.name = name
    bpy.context.collection.objects.link(obj)
    me = obj.data
    me.materials.clear()
    for r in ROLES:
        me.materials.append(material(r))
    mi = {r: i for i, r in enumerate(ROLES)}

    bm = bmesh.new()
    bm.from_mesh(me)
    deform = bm.verts.layers.deform.active

    hem = spec["hem"]           # Saum der Jacke (Höhe)
    boot = body.ankle_z + spec.get("boot", 0.16)
    gloves = spec.get("gloves", False)
    for z in (hem, boot, body.neck_z - 0.045, body.neck_z + 0.055):
        bisect(bm, (0, 0, z), (0, 0, 1))
    for sx in (1, -1):
        bisect(bm, (sx * (body.hand_x - 0.015), 0, 0), (1, 0, 0))
    # Stiefel: Zehen glätten (Füße als runde Schuhspitze)
    foot = [v for v in bm.verts if v.co.z < body.ankle_z + 0.02]
    for _ in range(8):
        bmesh.ops.smooth_vert(bm, verts=foot, factor=0.6, use_axis_x=True, use_axis_y=True, use_axis_z=False)
    # Zehen standen als Spitzen aus dem Stiefel: jeden Fuß auf seine konvexe Hülle ziehen (glatte Schuhkappe)
    for sx in (1, -1):
        part = [v for v in foot if v.co.x * sx > 0]
        if len(part) < 8:
            continue
        hb = bmesh.new()
        hv = [hb.verts.new(v.co.copy()) for v in part]
        bmesh.ops.convex_hull(hb, input=hv)
        for v in [v for v in hb.verts if not v.link_faces]:
            hb.verts.remove(v)
        tree = BVHTree.FromBMesh(hb)
        for v in part:
            loc = tree.find_nearest(v.co)[0]
            if loc is not None and v.co.z > body.ankle_z - 0.075:
                v.co = v.co.lerp(loc, 0.85)
        hb.free()
    bm.normal_update()

    def region(c):
        ax = abs(c.x)
        if ax > body.hand_x - 0.015 and c.z > body.chest_z:
            return "Handschuh" if gloves else "Haut"
        if ax > body.shoulder_x - 0.03 and c.z > body.chest_z - 0.02:
            return "Mantel"  # Ärmel (T-Pose: Arme liegen auf Halshöhe)
        if c.z > body.neck_z + 0.055:
            return "Haut"
        if c.z > body.neck_z - 0.045:
            return spec.get("neck", "Haut")
        if c.z > hem:
            return "Mantel"
        if c.z > boot:
            return "Hose"
        return "Schuhe"

    offset = {
        "Haut": 0.0, "Handschuh": 0.006, "Aermel": spec.get("sleeve", 0.022), "Mantel": spec.get("thick", 0.03),
        "Hose": 0.009, "Schuhe": 0.016, "Schal": 0.004, "Kragen": 0.004,
    }
    color = {"Aermel": "Mantel", "Kragen": "Mantel"}
    ribs = spec.get("ribs", 0.0)

    freg = {}
    for f in bm.faces:
        freg[f] = region(f.calc_center_median())

    # Ecken je Bereich aufteilen: jede Ecke bekommt je angrenzendem Bereich eine eigene Kopie
    bm2 = bmesh.new()
    dl2 = bm2.verts.layers.deform.verify()
    copies = {}
    for v in bm.verts:
        regs = {}
        for f in v.link_faces:
            regs.setdefault(freg[f], []).append(f.normal)
        for r, ns in regs.items():
            n = Vector((0, 0, 0))
            for x in ns:
                n += x
            n = n.normalized() if n.length > 1e-6 else v.normal
            # Vertex-Normale geglättet mit der echten Eckennormale (weiche Polsterung)
            n = (n + v.normal).normalized()
            off = offset[r]
            if r == "Mantel" and abs(v.co.x) > body.shoulder_x + 0.03 and v.co.z > body.chest_z:
                off = spec.get("sleeve", off)  # Ärmel etwas dünner, weich übergehend
            if ribs > 0 and r == "Mantel":
                if abs(v.co.x) > body.shoulder_x + 0.03 and v.co.z > body.chest_z:
                    off += ribs * 0.7 * abs(math.sin(abs(v.co.x) * math.pi / 0.08))
                else:
                    off += ribs * abs(math.sin(v.co.z * math.pi / 0.085))
            nv = bm2.verts.new(v.co + n * off)
            for k, w in v[deform].items():
                nv[dl2][k] = w
            copies[(v, r)] = nv
    for f in bm.faces:
        r = freg[f]
        try:
            nf = bm2.faces.new([copies[(v, r)] for v in f.verts])
        except ValueError:
            continue
        nf.material_index = mi[color.get(r, r)]
        nf.smooth = True
    # Kanten zwischen Bereichen mit verschiedener Dicke: Wand schließen (Saum, Ärmelkante)
    for e in bm.edges:
        if len(e.link_faces) != 2:
            continue
        ra, rb = freg[e.link_faces[0]], freg[e.link_faces[1]]
        if ra == rb or abs(offset[ra] - offset[rb]) < 1e-4:
            continue
        outer, inner = (ra, rb) if offset[ra] > offset[rb] else (rb, ra)
        v1, v2 = e.verts
        quad = [copies[(v1, outer)], copies[(v2, outer)], copies[(v2, inner)], copies[(v1, inner)]]
        try:
            nf = bm2.faces.new(quad)
            nf.material_index = mi[color.get(outer, outer)]
            nf.smooth = True
        except ValueError:
            pass
    bm.free()

    # Rock (langer Mantel): Ringe vom Becken bis zum Saum, umschließt beide Beine
    if spec.get("skirt_to"):
        add_skirt(bm2, dl2, obj, body, spec["skirt_to"], mi[spec.get("skirt_role", "Mantel")],
                  spec.get("thick", 0.03), ribs)
    if spec.get("hood"):
        add_blob(bm2, dl2, obj, Vector((0, body.head.y + 0.1, body.neck_z - 0.01)), Vector((0.115, 0.06, 0.085)),
                 {"spine_03": 0.6, "neck_01": 0.4}, mi["Besatz"], segs=28, rings=16)
    if spec.get("neck") in ("Schal", "Kragen"):
        add_neck_tube(bm2, dl2, obj, body, spec["neck"], mi[color.get(spec["neck"], spec["neck"])],
                      spec.get("thick", 0.03) + spec.get("ribs", 0.0))
    if spec.get("scarf_tail"):
        add_box(bm2, dl2, obj, Vector((0.05 if body.left_is_x else -0.05, body.head.y - 0.13, body.neck_z - 0.17)),
                Vector((0.07, 0.025, 0.24)), {"spine_03": 1.0}, mi["Schal"])
    if spec.get("belt"):
        bz = body.pelvis_z + 0.12
        add_body_tube(bm2, dl2, obj, body, bz - 0.025, bz + 0.025, body.shoulder_x - 0.04,
                      lambda t, th=spec.get("thick", 0.03): th + 0.02 + 0.004 * math.sin(math.pi * t),
                      {"spine_01": 0.6, "pelvis": 0.4}, {"spine_01": 0.6, "pelvis": 0.4}, mi["Schuhe"], rings=3)

    bmesh.ops.recalc_face_normals(bm2, faces=bm2.faces[:])
    bm2.to_mesh(me)
    bm2.free()
    me.update()
    # Augen und Brauen dazu
    for e in body.extras:
        c = e.copy()
        c.data = e.data.copy()
        bpy.context.collection.objects.link(c)
        c.data.materials.clear()
        c.data.materials.append(material("Augen" if "Eye" in e.name and "brow" not in e.name.lower() else "Haar"))
        bpy.ops.object.select_all(action='DESELECT')
        c.select_set(True)
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.join()
    return obj


def weights_dict(obj, names):
    return {obj.vertex_groups[n].index: w for n, w in names.items() if obj.vertex_groups.get(n)}


def ring_radii(pts, cy, z, seg, band=0.018):
    """Umriss des Körpers in Höhe z: je Winkel der größte Abstand von der Mitte (geglättet, rund)."""
    sel = [c for c in pts if abs(c.z - z) < band]
    rad = []
    for s_ in range(seg):
        a = 2 * math.pi * s_ / seg
        best = 0.0
        for c in sel:
            dx, dy = c.x, c.y - cy
            r = math.hypot(dx, dy)
            if r < 1e-6:
                continue
            da = abs((math.atan2(dy, dx) - a + math.pi) % (2 * math.pi) - math.pi)
            if da < 2.2 * math.pi / seg:
                best = max(best, r)
        rad.append(best)
    nz = [r for r in rad if r > 0]
    mean = sum(nz) / max(1, len(nz)) if nz else 0.12
    rad = [r if r > 0 else mean for r in rad]
    for _ in range(3):
        rad = [max(rad[i], 0.25 * rad[i - 1] + 0.5 * rad[i] + 0.25 * rad[(i + 1) % seg]) for i in range(seg)]
    return rad


def add_skirt(bm, dl, obj, body, hem_z, mat, thick, ribs):
    """Rock eines langen Mantels: liegt oben eng am Körper an (folgt dem Umriss), wird nach unten weiter,
    umschließt beide Beine. Oben zum Körper hin geschlossen, damit kein Rand absteht."""
    src = body.body.data
    top_z = body.pelvis_z + 0.10
    rings = 12
    seg = 32
    pel = obj.vertex_groups["pelvis"].index
    sp = obj.vertex_groups["spine_01"].index if obj.vertex_groups.get("spine_01") else pel
    il, ir = obj.vertex_groups["thigh_l"].index, obj.vertex_groups["thigh_r"].index
    pts = [v.co for v in src.vertices if hem_z - 0.04 < v.co.z < top_z + 0.04 and abs(v.co.x) < body.shoulder_x + 0.05]
    cy = sum(c.y for c in pts) / len(pts)
    ring_verts = []
    inner_top = []
    for k in range(rings + 1):
        t = k / rings
        z = top_z + (hem_z - top_z) * t
        rad = ring_radii(pts, cy, z, seg, 0.025)
        if k > 0:
            # nach unten nie enger als darüber (sonst zeichnet sich der Schritt ab), dabei weiter werden
            rad = [max(r, pr) for r, pr in zip(rad, prev)]
        prev = rad
        extra = thick + 0.004 + 0.045 * t * t
        ring = []
        for s_ in range(seg):
            a = 2 * math.pi * s_ / seg
            r = (rad[s_] + extra) * (1.0 + (ribs * 6.0 * abs(math.sin(z * math.pi / 0.085)) if ribs else 0.0))
            x = math.cos(a) * r
            v = bm.verts.new(Vector((x, cy + math.sin(a) * r, z)))
            side = smoothstep(-0.08, 0.08, x)
            if not body.left_is_x:
                side = 1.0 - side
            share = 0.85 * smoothstep(0.15, 0.8, t)
            top = 1.0 - smoothstep(0.0, 0.25, t)
            v[dl][sp] = 0.5 * top
            v[dl][pel] = (1.0 - share) - 0.5 * top
            v[dl][il] = share * side
            v[dl][ir] = share * (1.0 - side)
            ring.append(v)
            if k == 0:
                iv = bm.verts.new(Vector((math.cos(a) * (rad[s_] - 0.006), cy + math.sin(a) * (rad[s_] - 0.006), z + 0.004)))
                for kk, w in v[dl].items():
                    iv[dl][kk] = w
                inner_top.append(iv)
        ring_verts.append(ring)
    def quad(vs):
        f = bm.faces.new(vs)
        f.material_index = mat
        f.smooth = True
    for k in range(rings):
        for s_ in range(seg):
            quad([ring_verts[k][s_], ring_verts[k][(s_ + 1) % seg], ring_verts[k + 1][(s_ + 1) % seg], ring_verts[k + 1][s_]])
    for s_ in range(seg):  # oben zum Körper hin schließen
        n = (s_ + 1) % seg
        quad([inner_top[s_], inner_top[n], ring_verts[0][n], ring_verts[0][s_]])
    # Saum nach innen umgeschlagen (Stoffkante)
    last = ring_verts[-1]
    inner = []
    for v in last:
        c = v.co.copy()
        c.x *= 0.9
        c.y = cy + (c.y - cy) * 0.9
        nv = bm.verts.new(c + Vector((0, 0, 0.01)))
        for kk, w in v[dl].items():
            nv[dl][kk] = w
        inner.append(nv)
    for s_ in range(seg):
        quad([last[s_], last[(s_ + 1) % seg], inner[(s_ + 1) % seg], inner[s_]])


def add_blob(bm, dl, obj, center, radii, weights, mat, segs=12, rings=8):
    w = weights_dict(obj, weights)
    res = bmesh.ops.create_uvsphere(bm, u_segments=segs, v_segments=rings, radius=1.0)
    for v in res["verts"]:
        v.co = Vector((v.co.x * radii.x, v.co.y * radii.y, v.co.z * radii.z)) + center
        for k, x in w.items():
            v[dl][k] = x
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = mat
        f.smooth = True


def add_box(bm, dl, obj, center, size, weights, mat):
    w = weights_dict(obj, weights)
    res = bmesh.ops.create_cube(bm, size=1.0)
    for v in res["verts"]:
        v.co = Vector((v.co.x * size.x, v.co.y * size.y, v.co.z * size.z)) + center
        for k, x in w.items():
            v[dl][k] = x
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = mat


def add_neck_tube(bm, dl, obj, body, kind, mat, coat=0.03):
    """Schal/Kragen als glatter Schlauch um den Hals (statt die Haut aufzublasen, das gab Zacken am Kinn).
    coat: Dicke der Jacke darunter; unten muss der Schlauch darüber liegen, sonst sticht die Jacke durch."""
    if kind == "Schal":
        extra = lambda t: max(0.018 + 0.022 * math.sin(math.pi * t), (coat + 0.012) * (1.0 - t))
    else:
        extra = lambda t: max(0.012 + 0.016 * t, (coat + 0.012) * (1.0 - t) + 0.012 * t)
    add_body_tube(bm, dl, obj, body, body.neck_z - 0.06, body.neck_z + (0.045 if kind == "Schal" else 0.055),
                  body.shoulder_x * 0.55, extra, {"spine_03": 1.0}, {"spine_03": 0.35, "neck_01": 0.65}, mat)


def add_body_tube(bm, dl, obj, body, z0, z1, xlim, extra_fn, wlo, whi, mat, seg=28, rings=7):
    """Glatter Ring um den Körper zwischen z0 und z1, folgt dessen Umriss (Schal, Kragen, Gürtel)."""
    src = body.body.data
    pts = [v.co for v in src.vertices if z0 - 0.03 < v.co.z < z1 + 0.03 and abs(v.co.x) < xlim]
    cy = sum(c.y for c in pts) / len(pts)
    w_lo = weights_dict(obj, wlo)
    w_hi = weights_dict(obj, whi)
    outer = []
    inner_lo, inner_hi = [], []
    for k in range(rings + 1):
        t = k / rings
        z = z0 + (z1 - z0) * t
        band = [c for c in pts if abs(c.z - z) < 0.018]
        rad = []
        for s_ in range(seg):
            a = 2 * math.pi * s_ / seg
            best = 0.0
            for c in band:
                dx, dy = c.x, c.y - cy
                r = math.hypot(dx, dy)
                if r < 1e-6:
                    continue
                da = abs((math.atan2(dy, dx) - a + math.pi) % (2 * math.pi) - math.pi)
                if da < 2.2 * math.pi / seg:
                    best = max(best, r)
            rad.append(best)
        mean = sum(r for r in rad if r > 0) / max(1, sum(1 for r in rad if r > 0))
        rad = [r if r > 0 else mean for r in rad]
        for _ in range(3):  # rund glätten
            rad = [max(rad[i], 0.25 * rad[i - 1] + 0.5 * rad[i] + 0.25 * rad[(i + 1) % seg]) for i in range(seg)]
        extra = extra_fn(t)
        ring = []
        for s_ in range(seg):
            a = 2 * math.pi * s_ / seg
            r = rad[s_] + extra
            v = bm.verts.new(Vector((math.cos(a) * r, cy + math.sin(a) * r, z)))
            for kk, x in (w_lo if t < 0.5 else w_hi).items():
                v[dl][kk] = x
            ring.append(v)
            if k == 0 or k == rings:
                iv = bm.verts.new(Vector((math.cos(a) * (rad[s_] - 0.004), cy + math.sin(a) * (rad[s_] - 0.004), z)))
                for kk, x in (w_lo if t < 0.5 else w_hi).items():
                    iv[dl][kk] = x
                (inner_lo if k == 0 else inner_hi).append(iv)
        outer.append(ring)
    def quad(vs):
        f = bm.faces.new(vs)
        f.material_index = mat
        f.smooth = True
    for k in range(rings):
        for s_ in range(seg):
            quad([outer[k][s_], outer[k][(s_ + 1) % seg], outer[k + 1][(s_ + 1) % seg], outer[k + 1][s_]])
    for s_ in range(seg):  # Ränder oben und unten zum Hals hin schließen
        n = (s_ + 1) % seg
        quad([inner_lo[s_], inner_lo[n], outer[0][n], outer[0][s_]])
        quad([outer[-1][s_], outer[-1][n], inner_hi[n], inner_hi[s_]])


def add_ring(bm, dl, obj, body, z, height, extra, mat):
    """Gürtel: schmaler Ring um die Taille (Gewichte wie der Körper an dieser Höhe: Becken/Wirbel)."""
    src = body.body.data
    band = [v.co for v in src.vertices if abs(v.co.z - z) < 0.02 and abs(v.co.x) < body.shoulder_x]
    cy = sum(c.y for c in band) / len(band)
    rx = max(abs(c.x) for c in band) + extra
    ry = max(abs(c.y - cy) for c in band) + extra
    w = weights_dict(obj, {"spine_01": 0.6, "pelvis": 0.4})
    seg = 24
    rings = []
    for dz in (-height / 2, height / 2):
        ring = []
        for s in range(seg):
            a = 2 * math.pi * s / seg
            v = bm.verts.new(Vector((math.cos(a) * rx, cy + math.sin(a) * ry, z + dz)))
            for k, x in w.items():
                v[dl][k] = x
            ring.append(v)
        rings.append(ring)
    for s in range(seg):
        f = bm.faces.new([rings[0][s], rings[0][(s + 1) % seg], rings[1][(s + 1) % seg], rings[1][s]])
        f.material_index = mat
        f.smooth = True


def head_piece(body, name, role, select, off, extra=None, cuts=()):
    """Mütze/Frisur: Kopfflächen nach select, nach außen gedrückt; extra(bm, dl, obj, mi) fügt Formen an."""
    src = body.body
    obj = src.copy()
    obj.data = src.data.copy()
    obj.name = name
    obj.data.name = name
    bpy.context.collection.objects.link(obj)
    me = obj.data
    me.materials.clear()
    for r in ROLES:
        me.materials.append(material(r))
    mi = {r: i for i, r in enumerate(ROLES)}
    bm = bmesh.new()
    bm.from_mesh(me)
    dl = bm.verts.layers.deform.active
    for co, no in cuts:
        bisect(bm, co, no)
    bm.normal_update()
    keep = {f for f in bm.faces if select(f.calc_center_median())}
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f not in keep], context='FACES_ONLY')
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    bm.normal_update()
    edge = {v for e in bm.edges if e.is_boundary for v in e.verts}
    for v in bm.verts:
        o = off(v.co) if callable(off) else off
        v.co += v.normal * (o * (0.6 if v in edge else 1.0))
    # Dicke: Rand nach innen umschlagen
    bnd = [e for e in bm.edges if e.is_boundary]
    res = bmesh.ops.extrude_edge_only(bm, edges=bnd)
    for v in [g for g in res["geom"] if isinstance(g, bmesh.types.BMVert)]:
        v.co -= v.normal * 0.01 if v.normal.length > 0 else Vector()
    for f in bm.faces:
        f.material_index = mi[role]
        f.smooth = True
    if extra:
        extra(bm, dl, obj, mi)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    bm.to_mesh(me)
    bm.free()
    return obj


def prop(body, name, build):
    """Gegenstand in der rechten Hand (Gewicht 100 % hand_r). T-Pose: Arm zeigt zur Seite."""
    me = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    for g in body.body.vertex_groups:
        obj.vertex_groups.new(name=g.name)
    for r in ROLES:
        me.materials.append(material(r))
    mi = {r: i for i, r in enumerate(ROLES)}
    bm = bmesh.new()
    dl = bm.verts.layers.deform.verify()
    hand = body.arm.data.bones["hand_r"]
    hx = (body.arm.matrix_world @ hand.head_local)
    side = -1.0 if body.left_is_x else 1.0  # rechte Seite in x
    build(bm, dl, obj, mi, hx, side)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    bm.to_mesh(me)
    bm.free()
    obj.parent = body.arm
    m = obj.modifiers.new("Armature", 'ARMATURE')
    m.object = body.arm
    return obj


def cube(bm, dl, obj, center, size, group, mat, rot_z=0.0):
    w = obj.vertex_groups[group].index
    res = bmesh.ops.create_cube(bm, size=1.0)
    for v in res["verts"]:
        c = Vector((v.co.x * size.x, v.co.y * size.y, v.co.z * size.z))
        if rot_z:
            c.rotate(__import__("mathutils").Euler((0, 0, rot_z)))
        v.co = c + center
        v[dl][w] = 1.0
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = mat


def build_bag(bm, dl, obj, mi, hx, side):
    # Tüte hängt nach dem Senken des Arms nach unten: in der T-Pose liegt sie in Armrichtung (außen)
    c = hx + Vector((side * 0.22, 0.0, 0.0))
    cube(bm, dl, obj, c, Vector((0.28, 0.24, 0.09)), "hand_r", mi["Tasche"])
    cube(bm, dl, obj, hx + Vector((side * 0.06, 0.0, 0.0)), Vector((0.06, 0.012, 0.012)), "hand_r", mi["Tasche"])


def build_shovel(bm, dl, obj, mi, hx, side):
    # Stiel setzt den Unterarm fort, Blatt am Ende
    stiel_len = 1.15
    c = hx + Vector((side * (stiel_len * 0.5 - 0.3), 0.0, 0.0))
    cube(bm, dl, obj, c, Vector((stiel_len, 0.03, 0.03)), "hand_r", mi["Stiel"])
    end = hx + Vector((side * (stiel_len - 0.3), 0.0, 0.0))
    cube(bm, dl, obj, end + Vector((side * 0.16, 0.0, 0.0)), Vector((0.32, 0.36, 0.015)), "hand_r", mi["Blatt"])
    cube(bm, dl, obj, end + Vector((side * 0.16, 0.0, 0.035)), Vector((0.32, 0.015, 0.07)), "hand_r", mi["Blatt"])


# ---------------------------------------------------------------------------
# Begleiter: Hund (an der Leine) und Schlitten (an der Schnur). Eigene kleine Skelette.
# Blender: -y vorn, z oben. Die Leine/Schnur ist ein eigenes Glied, das das Spiel zur Hand dreht.
# ---------------------------------------------------------------------------
def make_armature(name, bones):
    """bones: Liste (name, head, tail, parent)."""
    arm_data = bpy.data.armatures.new(name + "_skel")
    arm = bpy.data.objects.new(name + "_rig", arm_data)
    bpy.context.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    arm.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    eb = {}
    for bn, head, tail, parent in bones:
        b = arm_data.edit_bones.new(bn)
        b.head = Vector(head)
        b.tail = Vector(tail)
        if parent:
            b.parent = eb[parent]
            b.use_connect = False
        eb[bn] = b
    bpy.ops.object.mode_set(mode='OBJECT')
    arm.select_set(False)
    return arm


def seg_dist(p, a, b):
    ab = b - a
    t = max(0.0, min(1.0, (p - a).dot(ab) / max(ab.length_squared, 1e-9)))
    return (p - (a + ab * t)).length


def skin_to(obj, arm, deform, fixed=None):
    """Gewichte nach Abstand zu den Knochen (zwei nächste). fixed: {material_index: bone} = 100 % an einem Knochen."""
    groups = {}
    for bn in [b.name for b in arm.data.bones]:
        groups[bn] = obj.vertex_groups.new(name=bn)
    segs = [(bn, arm.data.bones[bn].head_local.copy(), arm.data.bones[bn].tail_local.copy()) for bn in deform]
    me = obj.data
    vmat = {}
    if fixed:
        for poly in me.polygons:
            if poly.material_index in fixed:
                for vi in poly.vertices:
                    vmat[vi] = fixed[poly.material_index]
    for v in me.vertices:
        if v.index in vmat:
            bn = vmat[v.index]
            if callable(bn):
                bn = bn(v.co)
            groups[bn].add([v.index], 1.0, 'REPLACE')
            continue
        ds = sorted(((seg_dist(v.co, a, b), bn) for bn, a, b in segs))[:2]
        w = [1.0 / max(d, 0.004) ** 4 for d, _ in ds]
        tot = sum(w)
        for (d, bn), wi in zip(ds, w):
            groups[bn].add([v.index], wi / tot, 'REPLACE')
    obj.parent = arm
    m = obj.modifiers.new("Armature", 'ARMATURE')
    m.object = arm


def ellipsoid(bm, center, radii, mat=0, segs=14, rings=10):
    res = bmesh.ops.create_uvsphere(bm, u_segments=segs, v_segments=rings, radius=1.0)
    for v in res["verts"]:
        v.co = Vector((v.co.x * radii[0], v.co.y * radii[1], v.co.z * radii[2])) + Vector(center)
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = mat


def capsule(bm, a, b, r, mat=0):
    a = Vector(a)
    b = Vector(b)
    d = b - a
    n = max(2, int(d.length / (r * 0.8)) + 1)
    for i in range(n + 1):
        c = a + d * (i / n)
        ellipsoid(bm, c, (r, r, r), mat, 10, 7)


def box(bm, center, size, mat, rot=None):
    res = bmesh.ops.create_cube(bm, size=1.0)
    for v in res["verts"]:
        c = Vector((v.co.x * size[0], v.co.y * size[1], v.co.z * size[2]))
        if rot is not None:
            c = rot @ c
        v.co = c + Vector(center)
    for f in {f for v in res["verts"] for f in v.link_faces}:
        f.material_index = mat


def mesh_obj(name, build, roles):
    me = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    for r in roles:
        me.materials.append(material(r))
    bm = bmesh.new()
    build(bm)
    bm.to_mesh(me)
    bm.free()
    return obj


def remeshed(obj, voxel, ratio):
    """Einzelteile zu einer weichen Hülle verschmelzen, dann vereinfachen."""
    r = obj.modifiers.new("Remesh", 'REMESH')
    r.mode = 'VOXEL'
    r.voxel_size = voxel
    r.use_smooth_shade = True
    d = obj.modifiers.new("Decimate", 'DECIMATE')
    d.ratio = ratio
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(obj.evaluated_get(dg))
    old = obj.data
    obj.modifiers.clear()
    obj.data = me
    bpy.data.meshes.remove(old)
    for poly in me.polygons:
        poly.use_smooth = True
        poly.material_index = 0
    return obj


def join(objs, name):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.join()
    objs[0].name = name
    objs[0].data.name = name
    return objs[0]


DOG_ROLES = ["Haar", "Augen", "Besatz", "Tasche"]
LEASH = 1.35


def build_dog():
    hip = (0.0, 0.24, 0.42)
    bones = [
        ("root", hip, (0.0, 0.10, 0.44), None),
        ("spine", (0.0, 0.10, 0.44), (0.0, -0.16, 0.46), "root"),
        ("neck", (0.0, -0.20, 0.50), (0.0, -0.33, 0.60), "spine"),
        ("head", (0.0, -0.33, 0.60), (0.0, -0.56, 0.59), "neck"),
        ("tail", (0.0, 0.33, 0.47), (0.0, 0.52, 0.60), "root"),
        ("thigh_l", (0.08, 0.25, 0.40), (0.08, 0.31, 0.20), "root"),
        ("shin_l", (0.08, 0.31, 0.20), (0.08, 0.27, 0.0), "thigh_l"),
        ("thigh_r", (-0.08, 0.25, 0.40), (-0.08, 0.31, 0.20), "root"),
        ("shin_r", (-0.08, 0.31, 0.20), (-0.08, 0.27, 0.0), "thigh_r"),
        ("arm_l", (0.08, -0.15, 0.38), (0.08, -0.15, 0.18), "spine"),
        ("hand_l", (0.08, -0.15, 0.18), (0.08, -0.18, 0.0), "arm_l"),
        ("arm_r", (-0.08, -0.15, 0.38), (-0.08, -0.15, 0.18), "spine"),
        ("hand_r", (-0.08, -0.15, 0.18), (-0.08, -0.18, 0.0), "arm_r"),
        # Leine am Halsband in zwei Hälften (hängt in der Mitte durch); das Spiel dreht sie zur Hand
        ("leash", (0.0, -0.26, 0.56), (0.0, -0.26 - LEASH * 0.3, 0.56 + LEASH * 0.4), "root"),
        ("leash2", (0.0, -0.26 - LEASH * 0.3, 0.56 + LEASH * 0.4), (0.0, -0.26 - LEASH * 0.6, 0.56 + LEASH * 0.8), "leash"),
        ("leash_end", (0.0, -0.26 - LEASH * 0.6, 0.56 + LEASH * 0.8), (0.0, -0.26 - LEASH * 0.6, 0.62 + LEASH * 0.8), "leash2"),
    ]
    arm = make_armature("dog", bones)

    def fur(bm):
        ellipsoid(bm, (0, 0.05, 0.44), (0.105, 0.26, 0.115))
        ellipsoid(bm, (0, -0.15, 0.45), (0.115, 0.12, 0.13))
        capsule(bm, (0, -0.2, 0.5), (0, -0.32, 0.6), 0.065)
        ellipsoid(bm, (0, -0.39, 0.62), (0.075, 0.085, 0.075))
        ellipsoid(bm, (0, -0.49, 0.592), (0.04, 0.07, 0.038))
        for sx in (1, -1):
            ellipsoid(bm, (sx * 0.065, -0.36, 0.64), (0.018, 0.04, 0.065))  # Schlappohr
            capsule(bm, (sx * 0.08, 0.22, 0.40), (sx * 0.08, 0.31, 0.20), 0.045)
            capsule(bm, (sx * 0.08, 0.31, 0.20), (sx * 0.08, 0.27, 0.02), 0.028)
            capsule(bm, (sx * 0.08, -0.15, 0.38), (sx * 0.08, -0.15, 0.18), 0.038)
            capsule(bm, (sx * 0.08, -0.15, 0.18), (sx * 0.08, -0.18, 0.02), 0.028)
        capsule(bm, (0, 0.32, 0.47), (0, 0.5, 0.59), 0.024)

    body = remeshed(mesh_obj("dog_body", fur, DOG_ROLES), 0.012, 0.18)

    def details(bm):
        for sx in (1, -1):
            ellipsoid(bm, (sx * 0.034, -0.452, 0.648), (0.012, 0.012, 0.012), 1, 8, 6)
        ellipsoid(bm, (0, -0.562, 0.598), (0.02, 0.016, 0.016), 1, 8, 6)
        # Halsband: Band um den Hals (schräg wie der Hals)
        from mathutils import Matrix
        rot = Matrix.Rotation(math.radians(-50), 3, 'X')
        segs = 16
        rings = []
        for k, (rad, z) in enumerate(((0.072, -0.014), (0.072, 0.014))):
            ring = []
            for i in range(segs):
                ang = 2 * math.pi * i / segs
                c = Vector((math.cos(ang) * rad, math.sin(ang) * rad, z))
                ring.append(bm.verts.new(rot @ c + Vector((0, -0.255, 0.53))))
            rings.append(ring)
        for i in range(segs):
            f = bm.faces.new((rings[0][i], rings[0][(i + 1) % segs], rings[1][(i + 1) % segs], rings[1][i]))
            f.material_index = 2
        # Leine: dünner Strang entlang des Leinen-Glieds
        a = Vector((0.0, -0.26, 0.56))
        d = Vector((0.0, -0.6, 0.8))
        n = 12
        for i in range(n):
            c = a + d * (LEASH * (i + 0.5) / n)
            box(bm, c, (0.012, 0.012, LEASH / n + 0.004), 3, rot=Matrix.Rotation(math.atan2(0.6, 0.8), 3, 'X'))

    det = mesh_obj("dog_details", details, DOG_ROLES)
    dog = join([body, det], "dog_body")
    skin_to(dog, arm, ["root", "spine", "neck", "head", "tail", "thigh_l", "shin_l", "thigh_r", "shin_r",
                       "arm_l", "hand_l", "arm_r", "hand_r"],
            fixed={3: lambda co: "leash" if (co - Vector((0.0, -0.26, 0.56))).dot(Vector((0.0, -0.6, 0.8))) < LEASH * 0.5
                   else "leash2"})
    return dog, arm


SLED_ROLES = ["Stiel", "Blatt", "Tasche"]
ROPE = 1.5


def build_sled():
    front = (0.0, -0.47, 0.13)
    bones = [
        ("root", (0, 0, 0), (0, 0, 0.2), None),
        ("rope", front, (0.0, front[1] - ROPE * 0.5, front[2]), "root"),
        ("rope2", (0.0, front[1] - ROPE * 0.5, front[2]), (0.0, front[1] - ROPE, front[2]), "rope"),
        ("rope_end", (0.0, front[1] - ROPE, front[2]), (0.0, front[1] - ROPE, front[2] + 0.05), "rope2"),
    ]
    arm = make_armature("sled", bones)

    def parts(bm):
        from mathutils import Matrix
        for x in (-0.12, 0.0, 0.12):
            box(bm, (x, 0.02, 0.19), (0.1, 0.78, 0.025), 0)  # Latten
        for sx in (1, -1):
            box(bm, (sx * 0.17, 0.02, 0.165), (0.04, 0.8, 0.03), 0)  # Holme
            for y in (-0.25, 0.25):
                box(bm, (sx * 0.17, y, 0.09), (0.035, 0.05, 0.13), 0)  # Streben
            box(bm, (sx * 0.17, 0.05, 0.012), (0.03, 0.78, 0.024), 1)  # Kufe
            box(bm, (sx * 0.17, -0.40, 0.07), (0.03, 0.025, 0.15), 1, rot=Matrix.Rotation(math.radians(-35), 3, 'X'))
        box(bm, (0, -0.45, 0.13), (0.36, 0.03, 0.03), 0)  # vordere Querstange
        n = 10
        for i in range(n):
            c = Vector(front) + Vector((0, -ROPE * (i + 0.5) / n, 0))
            box(bm, c, (0.012, ROPE / n + 0.004, 0.012), 2)

    sled = mesh_obj("sled_body", parts, SLED_ROLES)
    skin_to(sled, arm, ["root"], fixed={2: lambda co: "rope" if co.y > front[1] - ROPE * 0.5 else "rope2"})
    return sled, arm


SNOW_ROLES = ["Haut", "Augen", "Schuhe", "Muetze", "Schal", "Stiel"]


def build_snowman():
    arm = make_armature("snowman", [("root", (0, 0, 0), (0, 0, 0.3), None)])

    def parts(bm):
        from mathutils import Matrix
        ellipsoid(bm, (0, 0, 0.30), (0.34, 0.34, 0.31), 0, 18, 12)
        ellipsoid(bm, (0, 0, 0.78), (0.25, 0.25, 0.23), 0, 16, 10)
        ellipsoid(bm, (0, 0, 1.13), (0.17, 0.17, 0.165), 0, 14, 10)
        for sx in (1, -1):
            ellipsoid(bm, (sx * 0.06, -0.15, 1.18), (0.02, 0.02, 0.02), 1, 6, 4)  # Kohle-Augen
        for z in (0.68, 0.80, 0.92):
            ellipsoid(bm, (0, -0.245 + (z - 0.8) ** 2 * 0.6, z), (0.025, 0.02, 0.025), 1, 6, 4)  # Knöpfe
        # Karotte: Kegel nach vorn
        res = bmesh.ops.create_cone(bm, cap_ends=True, segments=8, radius1=0.035, radius2=0.004, depth=0.17)
        rot = Matrix.Rotation(math.radians(90), 3, 'X')
        for v in res["verts"]:
            v.co = rot @ v.co + Vector((0, -0.24, 1.13))
        for f in {f for v in res["verts"] for f in v.link_faces}:
            f.material_index = 2
        # Hut
        res = bmesh.ops.create_cone(bm, cap_ends=True, segments=14, radius1=0.2, radius2=0.2, depth=0.025)
        for v in res["verts"]:
            v.co += Vector((0, 0, 1.27))
        for f in {f for v in res["verts"] for f in v.link_faces}:
            f.material_index = 3
        res = bmesh.ops.create_cone(bm, cap_ends=True, segments=14, radius1=0.12, radius2=0.12, depth=0.2)
        for v in res["verts"]:
            v.co += Vector((0, 0, 1.38))
        for f in {f for v in res["verts"] for f in v.link_faces}:
            f.material_index = 3
        # Schal
        res = bmesh.ops.create_cone(bm, cap_ends=False, segments=16, radius1=0.2, radius2=0.18, depth=0.07)
        for v in res["verts"]:
            v.co += Vector((0, 0, 0.97))
        for f in {f for v in res["verts"] for f in v.link_faces}:
            f.material_index = 4
        box(bm, (0.12, -0.17, 0.85), (0.07, 0.025, 0.22), 4, rot=Matrix.Rotation(math.radians(12), 3, 'Y'))
        # Stock-Arme
        for sx in (1, -1):
            box(bm, (sx * 0.42, 0, 0.88), (0.36, 0.025, 0.025), 5, rot=Matrix.Rotation(math.radians(sx * 25), 3, 'Y'))
            box(bm, (sx * 0.58, 0, 1.0), (0.12, 0.018, 0.018), 5, rot=Matrix.Rotation(math.radians(sx * 70), 3, 'Y'))

    o = mesh_obj("snowman_body", parts, SNOW_ROLES)
    for poly in o.data.polygons:
        poly.use_smooth = True
    skin_to(o, arm, ["root"])
    return o, arm


def build_snowball():
    arm = make_armature("snowball", [("root", (0, 0, 0), (0, 0, 0.1), None)])
    o = mesh_obj("snowball_body", lambda bm: ellipsoid(bm, (0, 0, 0), (0.07, 0.07, 0.07), 0, 10, 7), SNOW_ROLES)
    for poly in o.data.polygons:
        poly.use_smooth = True
    skin_to(o, arm, ["root"])
    return o, arm


def companions():
    objs, arms = [], []
    for build in (build_dog, build_sled, build_snowman, build_snowball):
        o, a = build()
        objs.append(o)
        arms.append(a)
    return objs, arms


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bodies = [Body("M", "Superhero_Male_FullBody.gltf"), Body("F", "Superhero_Female_FullBody.gltf")]
    made = []
    for b in bodies:
        hip = b.pelvis_z - 0.07
        outfits = {
            # Parka: hüftlang, Kapuze am Rücken (Fellbesatz), Handschuhe
            "parka": dict(hem=hip, thick=0.032, sleeve=0.025, neck="Kragen", hood=True, gloves=True),
            # Wollmantel bis übers Knie, Schal
            "coat": dict(hem=b.pelvis_z + 0.02, thick=0.022, sleeve=0.02, neck="Schal",
                         skirt_to=b.knee_z + 0.02),  # kein Gürtel: stand beim Bewegen aus dem Mantel
            # Daunenjacke: dick gesteppt
            "puffer": dict(hem=hip - (0.12 if b.tag == "F" else 0.0), thick=0.04, sleeve=0.03, neck="Kragen",
                           ribs=0.012, gloves=(b.tag == "M")),
        }
        for oname, spec in outfits.items():
            made.append(dress(b, "%s_outfit_%s" % (b.tag, oname), spec))

        hb = b.brow
        hy = b.head.y
        # Mütze mit Bommel
        def pompom(bm, dl, obj, mi, b=b):
            add_blob(bm, dl, obj, Vector((0, b.head.y + 0.01, b.top + 0.035)), Vector((0.045, 0.045, 0.04)),
                     {"Head": 1.0}, mi["Besatz"])
        made.append(head_piece(b, "%s_hat_beanie" % b.tag, "Muetze",
                               lambda c, hb=hb: c.z > hb - 0.01,
                               lambda co, hb=hb: 0.02 + (0.008 if co.z < hb + 0.03 else 0.0), pompom,
                               cuts=[((0, 0, hb - 0.01), (0, 0, 1))]))
        # Kurze Haare / lange Haare / Dutt
        short = lambda c, hb=hb, hy=hy, b=b: (c.z > hb + 0.015 or (c.z > b.neck_z + 0.075 and c.y > hy + 0.02)) and abs(c.x) < 0.2
        hcuts = [((0, 0, hb + 0.015), (0, 0, 1)), ((0, 0, b.neck_z + 0.075), (0, 0, 1)), ((0, hy + 0.02, 0), (0, 1, 0))]
        if b.tag == "M":
            made.append(head_piece(b, "M_hair_short", "Haar", short, 0.012, cuts=hcuts))
        else:
            def long_back(bm, dl, obj, mi, b=b):
                add_blob(bm, dl, obj, Vector((0, b.head.y + 0.075, b.neck_z - 0.02)), Vector((0.085, 0.045, 0.14)),
                         {"neck_01": 0.5, "spine_03": 0.5}, mi["Haar"])
            made.append(head_piece(b, "F_hair_long", "Haar", short, 0.016, long_back, cuts=hcuts))

            def bun(bm, dl, obj, mi, b=b):
                add_blob(bm, dl, obj, Vector((0, b.head.y + 0.09, b.top - 0.06)), Vector((0.055, 0.05, 0.05)),
                         {"Head": 1.0}, mi["Haar"])
            made.append(head_piece(b, "F_hair_bun", "Haar", short, 0.013, bun, cuts=hcuts))
        made.append(prop(b, "%s_bag" % b.tag, build_bag))
        made.append(prop(b, "%s_shovel" % b.tag, build_shovel))
        # Original-Körper wird nicht exportiert
        for e in b.extras:
            bpy.data.objects.remove(e, do_unlink=True)
        bpy.data.objects.remove(b.body, do_unlink=True)

    extra, extra_arms = companions()
    made += extra
    for o in made:
        log.append("  %s: %d Dreiecke" % (o.name, sum(len(p.vertices) - 2 for p in o.data.polygons)))
    bpy.ops.object.select_all(action='DESELECT')
    for o in made:
        o.select_set(True)
    for b in bodies:
        b.arm.select_set(True)
    for a in extra_arms:
        a.select_set(True)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', use_selection=True, export_skins=True,
                              export_animations=False, export_morph=False, export_materials='EXPORT',
                              export_texcoords=False, export_yup=True)
    log.append("geschrieben: " + OUT)


try:
    main()
except Exception:
    log.append(traceback.format_exc())
with open(LOG, "w", encoding="utf-8") as f:
    f.write("\n".join(log))
