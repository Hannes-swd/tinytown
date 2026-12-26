# TinyTown – Formen-Baukasten für Fahrzeuge (Hülle, Räder, Anbauteile).
#
# Wird von make_kit.py vor vehicle_kit.py mit exec() geladen und nutzt dessen Baukasten (Piece, role ...).
# Maße in Metern. Blender: X quer, Z oben, VORNE = -Y (im Spiel +Z). Ursprung = Mitte unten.
#
# Prinzip: Karosserie und Kabine sind EINE durchgehende Hülle. Scheiben sind Flächen dieser Hülle
# (nur andere Rolle), keine aufgesetzten Platten – sie folgen Säulen und Dach und können nicht herausragen.
#   _Shell = Pkw, Kleinbus, Pick-up, Oldtimer, Transporter (Haube + Kabine)
#   _Hull  = Bus, Lkw-Fahrerhaus, Straßenbahn, Zug (Kasten mit runden Ecken)
# Leuchten, Grill und Stoßfänger sind Flecken, die der gewölbten Front folgen (_fpatch).

_VEHICLE_INFO = []  # (name, Länge, Breite, Scheinwerferhöhe)
_CAR_DOORS = []     # Maße der Vordertür je Pkw (car_door_kit.py baut daraus die aufklappbare Tür)


# ===========================================================================
# Hilfen
# ===========================================================================
def _lerp_pts(pts, y):
    if y <= pts[0][0]:
        return pts[0][1]
    for (y0, z0), (y1, z1) in zip(pts, pts[1:]):
        if y <= y1:
            return z0 + (z1 - z0) * (y - y0) / max(1e-6, y1 - y0)
    return pts[-1][1]


def _smooth_line(pts, w):
    """Linienzug mit weich gerundeten Knicken (gleitender Mittelwert über +-w)."""
    pts = sorted(pts)
    lo, hi = pts[0][0], pts[-1][0]
    n = 40
    tab = []
    for i in range(161):
        y = lo + (hi - lo) * i / 160
        ww = min(w, y - lo, hi - y)
        if ww < 1e-4:
            tab.append((y, _lerp_pts(pts, y)))
            continue
        tab.append((y, sum(_lerp_pts(pts, y + ww * (2 * (k + 0.5) / n - 1)) for k in range(n)) / n))
    return lambda y: _lerp_pts(tab, y)


def _step(a, b, x):
    t = max(0.0, min(1.0, (x - a) / (b - a))) if abs(b - a) > 1e-9 else float(x >= b)
    return t * t * (3 - 2 * t)


def _shell_layer(p):
    return p.bm.faces.layers.int.get("shell") or p.bm.faces.layers.int.new("shell")


def _finish(p, bevel):
    """Punkte der Hülle verschweißen, echte Knicke scharf lassen, die übrigen Teile leicht fasen."""
    bm = p.bm
    wl = bm.edges.layers.float.get("bevel_weight_edge") or bm.edges.layers.float.new("bevel_weight_edge")
    lay = _shell_layer(p)
    verts = list({v for f in bm.faces if f[lay] for v in f.verts})
    if verts:
        bmesh.ops.remove_doubles(bm, verts=verts, dist=0.0008)
        shell = [f for f in bm.faces if f[lay]]
        bmesh.ops.dissolve_degenerate(bm, dist=0.0004, edges=list({e for f in shell for e in f.edges}))
        bmesh.ops.recalc_face_normals(bm, faces=[f for f in bm.faces if f[lay]])
    bm.normal_update()
    for e in bm.edges:
        sh = any(f[lay] for f in e.link_faces)
        ang = e.calc_face_angle(0.0) if len(e.link_faces) == 2 else 0.0
        if sh:
            e.smooth = ang < math.radians(38)
        elif ang > math.radians(50) and all(not f.smooth for f in e.link_faces):
            e[wl] = 1.0
        elif ang > math.radians(45):
            e.smooth = False
    obj = p.build(bevel=bevel)
    for m in obj.modifiers:
        m.limit_method = "WEIGHT"
    return obj


def _grid(p, rings, role_fn, cap_role):
    """Hülle aus Querschnitten (Ring von links unten über das Dach nach rechts unten, ungerade Punktzahl).
    role_fn(k, i) = Rolle der Fläche (None = offen), cap_role(vorn?, i) = Rolle der Stirnseite."""
    lay = _shell_layer(p)            # vor den Flächen anlegen (sonst werden Verweise ungültig)
    vs = [[p.bm.verts.new(q) for q in ring] for ring in rings]
    by_role = {}

    def put(r, f):
        by_role.setdefault(r, []).append(p.bm.faces.new(f))
    for k in range(len(vs) - 1):
        a, b = vs[k], vs[k + 1]
        for i in range(len(a) - 1):
            r = role_fn(k, i)
            if r is not None:
                put(r, (a[i], a[i + 1], b[i + 1], b[i]))
    for k in (0, len(vs) - 1):
        ring = vs[k]
        n = len(ring)
        m = n // 2
        for i in range(m - 1):
            put(cap_role(k == 0, i), (ring[i], ring[i + 1], ring[n - 2 - i], ring[n - 1 - i]))
        put(cap_role(k == 0, m - 1), (ring[m - 1], ring[m], ring[m + 1]))
    faces = []
    for r, fs in by_role.items():
        p._assign(fs, r, smooth=True)
        faces += fs
    return faces, lay


def _fpatch(p, role_name, fy, d, x0, x1, lo, hi, out=0.006, nx=6, nz=2, back=0.05):
    """Fleck auf der gewölbten Front (d=-1) oder dem Heck (d=+1); lo/hi = Höhe als Zahl oder f(t), t=0..1 von x0 nach x1."""
    flo = lo if callable(lo) else (lambda t, v=lo: v)
    fhi = hi if callable(hi) else (lambda t, v=hi: v)
    outer, inner = [], []
    for j in range(nz + 1):
        ro, ri = [], []
        for i in range(nx + 1):
            t = i / nx
            x = x0 + (x1 - x0) * t
            z = flo(t) + (fhi(t) - flo(t)) * j / nz
            y = fy(x, z)
            ro.append(p.bm.verts.new((x, y + d * out, z)))
            ri.append(p.bm.verts.new((x, y - d * back, z)))
        outer.append(ro)
        inner.append(ri)
    fs = [p.bm.faces.new((outer[j][i], outer[j][i + 1], outer[j + 1][i + 1], outer[j + 1][i]))
          for j in range(nz) for i in range(nx)]
    fs += [p.bm.faces.new((inner[j][i], inner[j + 1][i], inner[j + 1][i + 1], inner[j][i + 1]))
           for j in range(nz) for i in range(nx)]
    rim = [(outer[0][i], outer[0][i + 1], inner[0][i + 1], inner[0][i]) for i in range(nx)]
    rim += [(outer[nz][i], outer[nz][i + 1], inner[nz][i + 1], inner[nz][i]) for i in range(nx)]
    rim += [(outer[j][0], outer[j + 1][0], inner[j + 1][0], inner[j][0]) for j in range(nz)]
    rim += [(outer[j][nx], outer[j + 1][nx], inner[j + 1][nx], inner[j][nx]) for j in range(nz)]
    fs += [p.bm.faces.new(q) for q in rim]
    p._assign(fs, role_name, recalc=True)


# ===========================================================================
# Räder
# ===========================================================================
def _disc(p, role_name, s, y, z, prof, segments=22, smooth=True):
    """Drehfläche um die Radachse: prof = [(x außen, Radius)] von innen/außen nach zur Nabe, s = Seite.
    Die Flächen zeigen von der Achse weg bzw. nach außen (Umlaufsinn folgt dem Profil)."""
    rings = []
    for (x, r) in prof:
        if r < 1e-5:
            rings.append([p.bm.verts.new((s * x, y, z))])
        else:
            rings.append([p.bm.verts.new((s * x, y + r * math.cos(2 * math.pi * k / segments),
                                          z + r * math.sin(2 * math.pi * k / segments))) for k in range(segments)])
    fs = []
    for a, b in zip(rings, rings[1:]):
        for i in range(segments):
            j = (i + 1) % segments
            if len(b) == 1:
                q = (a[i], a[j], b[0])
            else:
                q = (a[i], a[j], b[j], b[i])
            fs.append(p.bm.faces.new(q if s < 0 else tuple(reversed(q))))
    p._assign(fs, role_name, smooth=smooth)
    # Umlaufsinn prüfen: die letzte Profilstufe zeigt nach außen (+s) oder vom Rad weg
    fs[-1].normal_update()
    dx = prof[-1][0] - prof[-2][0]
    dr = prof[-1][1] - prof[-2][1]
    want = Vector((s * -dr, 0, 0)) if abs(dr) > abs(dx) else None
    if want is not None:
        ok = fs[-1].normal.dot(want) > 0
    else:
        c = fs[-1].calc_center_median() - Vector((0, y, z))
        c.x = 0
        ok = fs[-1].normal.dot(c) * (1 if dx > 0 else -1) > 0
    if not ok:
        for f in fs:
            f.normal_flip()


def _wheel(p, s, x_out, y, r, w, style="alloy", blur=False):
    """Ein Rad: Reifen mit Flanke und Lauffläche, tiefe Felge mit echten Speichen, Nabe, Bremse.
    blur = schnell drehendes Rad: Speichen, Löcher und Schrauben zu einer glatten Scheibe verwischt."""
    xo, xi = abs(x_out), abs(x_out) - w
    _disc(p, "Reifen", s, y, r, [(xi, r * 0.92), (xi + 0.03, r * 0.985), (xi + 0.05, r), (xo - 0.05, r),
                                 (xo - 0.03, r * 0.985), (xo - 0.004, r * 0.90), (xo, r * 0.80), (xo - 0.012, r * 0.70)])
    if style == "classic":
        _disc(p, "Wand", s, y, r, [(xo + 0.001, r * 0.82), (xo + 0.004, r * 0.79), (xo + 0.002, r * 0.68)])
        _disc(p, "Metall", s, y, r, [(xo - 0.02, r * 0.70), (xo + 0.004, r * 0.67), (xo - 0.01, r * 0.60), (xo - 0.012, r * 0.44),
                                     (xo + 0.022, r * 0.36), (xo + 0.040, r * 0.16), (xo + 0.044, 0.0)])
        for k in range(0 if blur else 8):                          # Lüftungsschlitze der Radkappe
            a = 2 * math.pi * k / 8
            c = r * 0.52
            m = Matrix.Translation((s * (xo - 0.010), y + c * math.cos(a), r + c * math.sin(a))) @ Matrix.Rotation(a, 4, "X")
            p.box_m("Reifen", m, 0.008, r * 0.10, r * 0.045)
        return
    rim = r * 0.70
    _disc(p, "Reifen", s, y, r, [(xo - 0.080, rim), (xo - 0.085, 0.0)], segments=16, smooth=False)
    _disc(p, "Rahmen", s, y, r, [(xo - 0.012, rim * 1.03), (xo - 0.005, rim * 0.98), (xo - 0.020, rim * 0.91), (xo - 0.080, rim * 0.87)])
    if style == "steel":
        _disc(p, "Rahmen", s, y, r, [(xo - 0.05, rim * 0.89), (xo - 0.028, rim * 0.74), (xo - 0.030, rim * 0.46), (xo - 0.004, rim * 0.40),
                                     (xo + 0.006, rim * 0.30), (xo + 0.007, 0.0)])
        if blur:
            _disc(p, "Metall", s, y, r, [(xo - 0.0265, rim * 0.72), (xo - 0.0270, rim * 0.53)], smooth=False)
        for k in range(0 if blur else 10):
            a = 2 * math.pi * k / 10
            c = rim * 0.62
            m = Matrix.Translation((s * (xo - 0.027), y + c * math.cos(a), r + c * math.sin(a))) @ Matrix.Rotation(a, 4, "X")
            p.box_m("Reifen", m, 0.010, rim * 0.13, rim * 0.17)
        for k in range(0 if blur else 6):
            a = 2 * math.pi * k / 6
            c = rim * 0.22
            p.rod("Reifen", (s * (xo + 0.004), y + c * math.cos(a), r + c * math.sin(a)),
                  (s * (xo + 0.016), y + c * math.cos(a), r + c * math.sin(a)), rim * 0.045, segments=5, smooth=False)
        return
    _disc(p, "Metall", s, y, r, [(xo - 0.072, rim * 0.64), (xo - 0.070, rim * 0.2)], segments=16, smooth=False)  # Bremsscheibe
    n, wo, wi, twin = {"alloy": (5, 0.13, 0.20, True), "multi": (10, 0.085, 0.075, False),
                       "sport": (7, 0.075, 0.16, False)}.get(style, (5, 0.13, 0.20, True))
    if blur:
        _disc(p, "Metall", s, y, r, [(xo - 0.020, rim * 0.93), (xo - 0.012, rim * 0.55), (xo - 0.006, rim * 0.16)])
    for k in range(0 if blur else n):
        a = 2 * math.pi * (k + 0.5) / n + math.pi / 2
        for o in ((-0.13, 0.13) if twin else (0.0,)):
            ends = ((rim * 0.16, (wi * 0.55 if twin else wi) / 2, a + o * 0.6, xo - 0.004),
                    (rim * 0.93, (wo * 0.62 if twin else wo) / 2, a + o, xo - 0.018))
            q = []
            for (rad, hw_, an, xx) in ends:
                ca, sa = math.cos(an), math.sin(an)
                for e in (-1, 1):
                    yy = y + rad * ca - e * hw_ * rim * sa
                    zz = r + rad * sa + e * hw_ * rim * ca
                    q.append((p.bm.verts.new((s * xx, yy, zz)), p.bm.verts.new((s * (xx - 0.03), yy, zz))))
            (a0, a1), (b0, b1), (c0, c1), (d0, d1) = q
            fs = [p.bm.faces.new(f) for f in ((a0, b0, d0, c0), (a0, c0, c1, a1), (b0, b1, d1, d0), (a1, c1, d1, b1),
                                              (c0, d0, d1, c1), (a0, a1, b1, b0))]
            p._assign(fs, "Rahmen", recalc=True)
    p.rod("Rahmen", (s * (xo - 0.05), y, r), (s * (xo + 0.006), y, r), rim * 0.25, rim * 0.21, segments=14, smooth=True)
    p.rod("Reifen", (s * (xo - 0.02), y, r), (s * (xo + 0.009), y, r), rim * 0.13, segments=12, smooth=False)


def _axle(p, hw, y, r, w, style, dual=False, inset=0.03):
    """Alle Räder sind eigene Bauteile in Fahrzeug-Koordinaten: <modell>_wheel<Achse>_p / _n (Achse 1 = vorn, lenkt),
    dazu _wheelblur<Achse>_p / _n für schnelle Fahrt. Das Spiel dreht sie um die Mitte ihrer Begrenzung."""
    p.axles = getattr(p, "axles", 0) + 1
    if (y < 0) != (p.axles == 1):
        raise RuntimeError("%s: erste Achse muss die Vorderachse sein" % p.name)
    for blur in (False, True):
        for s, tag in ((1, "p"), (-1, "n")):
            q = Piece("%s_wheel%s%d_%s" % (p.name, "blur" if blur else "", p.axles, tag))
            x_out = s * (hw - inset)
            _wheel(q, s, x_out, y, r, w, style, blur)
            if dual:
                _wheel(q, s, x_out - s * (w + 0.03), y, r, w, "steel", blur)
            _finish(q, 0.004)


def _arch_liner(p, hw, y, r, zb, inner=0.3, gap=0.065):
    """Dunkler Radkasten: Wand innen und Bogen über dem Rad."""
    p.box("Reifen", -(hw - inner), y - r - gap, r * 0.45, hw - inner, y + r + gap, zb + r + gap)
    for s in (-1, 1):
        prev = None
        for k in range(13):
            a = math.pi * k / 12
            q = (y + (r + gap + 0.012) * math.cos(a), zb + (r + gap + 0.012) * math.sin(a) * 0.95)
            if prev:
                x0, x1 = s * (hw - inner), s * (hw - 0.06)
                f = p.bm.faces.new([p.bm.verts.new(c) for c in ((x0, prev[0], prev[1]), (x1, prev[0], prev[1]),
                                                                (x1, q[0], q[1]), (x0, q[0], q[1]))])
                f.normal_update()
                if f.normal.dot(Vector((0, y - q[0], zb - q[1] - 0.01))) < 0:
                    f.normal_flip()
                p._assign([f], "Reifen")
            prev = q


# ===========================================================================
# Anbauteile
# ===========================================================================
def _seam(p, hw_fn, y, z0, z1, rad=0.0065):
    """Türspalt: feine dunkle Linie, folgt der Wölbung der Flanke."""
    for s in (-1, 1):
        pts = [(s * (hw_fn(y, z0 + (z1 - z0) * k / 6) - rad * 0.35), y, z0 + (z1 - z0) * k / 6) for k in range(7)]
        p.tube("Reifen", pts, [rad] * 7, sides=4, smooth=False, tip=False)


def _hseam(p, hw_fn, z, y0, y1, rad=0.0065, role_name="Reifen", n=10, out=0.0):
    """Waagerechte Linie auf der Flanke (Spalt, Zierleiste)."""
    for s in (-1, 1):
        pts = [(s * (hw_fn(y0 + (y1 - y0) * k / n, z) - rad * 0.35 + out), y0 + (y1 - y0) * k / n, z) for k in range(n + 1)]
        p.tube(role_name, pts, [rad] * (n + 1), sides=4, smooth=False, tip=False)


def _band(p, role_name, hw_fn, y0, y1, z0, z1, n=12, out=0.004, nz=3, sides=(-1, 1)):
    """Streifen/Beplankung auf der Flanke; z0/z1 = Zahl oder f(y)."""
    f0 = z0 if callable(z0) else (lambda y, v=z0: v)
    f1 = z1 if callable(z1) else (lambda y, v=z1: v)
    for s in sides:
        rows = []
        for j in range(nz + 1):
            row = []
            for i in range(n + 1):
                y = y0 + (y1 - y0) * i / n
                a, b = f0(y), max(f0(y), f1(y))
                z = a + (b - a) * j / nz
                row.append((s * (hw_fn(y, z) + (out if 0 < j < nz else out * 0.6)), y, z))
            rows.append(row)
        p.sheet(role_name, rows, up_hint=Vector((s, 0, 0)))


def _handle(p, hw_fn, y, z, role_name="Metall"):
    for s in (-1, 1):
        x = hw_fn(y + 0.08, z)
        p.box("Reifen", s * (x - 0.01), y + 0.02, z - 0.026, s * (x + 0.003), y + 0.15, z + 0.014)
        p.tube(role_name, [(s * (x - 0.002), y, z), (s * (x + 0.022), y + 0.03, z), (s * (x + 0.024), y + 0.13, z),
                           (s * (x - 0.002), y + 0.17, z)], [0.012] * 4, sides=5, tip=False)


def _mirrors(p, x, y, z, role_name="Lack", big=False):
    """Außenspiegel: gewölbtes Gehäuse am kurzen Fuß; hoher Doppelspiegel bei Transportern."""
    for s in (-1, 1):
        if not big:
            p.tube("Reifen", [(s * (x - 0.04), y + 0.03, z - 0.03), (s * (x + 0.06), y + 0.05, z)], [0.022, 0.018], sides=6, tip=False)
            p.ball(role_name, s * (x + 0.13), y + 0.045, z + 0.035, 0.1, subdiv=2, sx=1.0, sy=0.62, sz=0.68)
            p.box("Glas", s * (x + 0.065), y + 0.088, z - 0.012, s * (x + 0.195), y + 0.112, z + 0.082)
        else:
            for zz in (z - 0.02, z + 0.20):
                p.tube("Reifen", [(s * (x - 0.04), y + 0.06, zz), (s * (x + 0.12), y + 0.03, zz)], [0.016, 0.016], sides=5, tip=False)
            p.box(role_name, s * (x + 0.07), y - 0.02, z - 0.10, s * (x + 0.22), y + 0.07, z + 0.25)
            p.box("Glas", s * (x + 0.082), y + 0.07, z + 0.02, s * (x + 0.208), y + 0.078, z + 0.235)
            p.box("Glas", s * (x + 0.082), y + 0.07, z - 0.085, s * (x + 0.208), y + 0.078, z + 0.0)


def _plate(p, y, z, front=True, w=0.26, h=0.055):
    """Kennzeichen: Halter, weißes Schild, blauer Streifen, dunkle Schrift."""
    d = -1 if front else 1
    p.box("Reifen", -w - 0.012, y - d * 0.03, z - h - 0.012, w + 0.012, y + d * 0.010, z + h + 0.012)
    p.box("Wand", -w, y, z - h, w, y + d * 0.015, z + h)
    p.box("Tuer", -w + 0.005, y + d * 0.010, z - h + 0.006, -w + 0.05, y + d * 0.018, z + h - 0.006)
    for k, wd in enumerate((0.035, 0.035, 0.045, 0.02, 0.045, 0.035, 0.035)):
        x = -w + 0.075 + k * 0.06
        p.box("Reifen", x, y + d * 0.010, z - h * 0.55, x + wd, y + d * 0.018, z + h * 0.55)


def _rect_lamp(p, role_name, x0, x1, y, z0, z1, front=True, depth=0.05):
    """Leuchte im dunklen Gehäuse (Lkw, Bus, Bahn); die Scheibe ist in Felder geteilt."""
    d = -1 if front else 1
    a, b = min(x0, x1), max(x0, x1)
    p.box("Reifen", a - 0.014, y - d * depth, z0 - 0.014, b + 0.014, y + d * 0.022, z1 + 0.014)
    n = max(1, int(round((b - a) / 0.16)))
    for k in range(n):
        p.box(role_name, a + (b - a) * k / n + 0.004, y, z0, a + (b - a) * (k + 1) / n - 0.004, y + d * 0.03, z1)


def _round_lamp(p, role_name, x, y, z, rad, front=True, chrome=True):
    d = -1 if front else 1
    if chrome:
        p.rod("Metall", (x, y - d * 0.08, z), (x, y + d * 0.022, z), rad, rad * 0.97, segments=20, smooth=True)
    p.rod("Reifen", (x, y, z), (x, y + d * 0.026, z), rad * 0.88, segments=20, smooth=False)
    p.ball(role_name, x, y + d * 0.018, z, rad * 0.80, subdiv=2, sy=0.35)


def _wiper(p, a, b):
    a, b = Vector(a), Vector(b)
    p.rod("Reifen", a, b, 0.009, segments=4, smooth=False)
    o = Vector((0, -0.008, 0.008))
    p.rod("Reifen", a.lerp(b, 0.35) + o, b + o, 0.012, 0.007, segments=4, smooth=False)


def _lightbar(p, y, z, hw, length=0.30):
    """Blaulicht-Balken: flacher Sockel, abgeschrägte blaue Hauben, helles Mittelfeld."""
    p.box("Reifen", -hw, y - length * 0.42, z, hw, y + length * 0.42, z + 0.035)
    for s in (-1, 1):
        a, b = s * hw * 0.28, s * hw
        p.prism("Tuer", [(y - length / 2, z + 0.035), (y + length / 2, z + 0.035), (y + length * 0.40, z + 0.115),
                         (y + length * 0.2, z + 0.135), (y - length * 0.2, z + 0.135), (y - length * 0.40, z + 0.115)],
                "x", min(a, b), max(a, b))
        p.box("Metall", s * hw * 0.62 - 0.012, y - length / 2 - 0.002, z + 0.03, s * hw * 0.62 + 0.012, y + length / 2 + 0.002, z + 0.138)
        p.box("Reifen", s * hw * 0.8 - 0.03, y - 0.05, z - 0.08, s * hw * 0.8 + 0.03, y + 0.05, z + 0.01)
    p.box("Metall", -hw * 0.27, y - length * 0.40, z + 0.035, hw * 0.27, y + length * 0.40, z + 0.10)


def _beacon(p, x, y, z, role_name="Schild"):
    p.cyl("Reifen", z, z + 0.05, 0.085, 0.075, segments=14, x=x, y=y)
    p.lathe(role_name, [(0.066, z + 0.05), (0.066, z + 0.13), (0.055, z + 0.17), (0.03, z + 0.19), (0.0, z + 0.195)], segments=14, x=x, y=y)


# ===========================================================================
# Hülle für Pkw und Transporter
# ===========================================================================
class _Shell:
    """top = Haube/Gürtellinie/Heck [(y, z)] von vorn nach hinten, glass = (y_a, y_a2, y_c2, y_c, belt, roof):
    Scheibenfuß vorn, Dachkante vorn, Dachkante hinten, Fuß hinten. windows = (Anfang, Ende) der Seitenscheiben."""

    LV = (0.0, 0.035, 0.10, 0.2, 0.33, 0.46, 0.58, 0.68, 0.78, 0.86, 0.92, 0.965, 1.0)   # Höhenstufen der Flanke
    UC = (0.93, 0.78, 0.55, 0.28, 0.0)                                                   # Spalten auf Dach/Haube

    def __init__(self, length, width, zb, r, wf, wr, top, glass, pillars=(), windows=None, tumble=0.16, rx=0.34, ry=0.30,
                 gin=0.045, a_frame=0.075, c_frame=0.12, front_glass=True, rear_glass=True, crown=0.045, crease=0.62,
                 lean=0.12, flare=0.018, arch=0.065, bow=0.09, end_round=0.10, open_bed=None, pillar_w=0.030):
        self.zb, self.r, self.wf, self.wr = zb, r, wf, wr
        self.pillars, self.windows, self.tumble, self.rx, self.ry = pillars, windows, tumble, rx, ry
        self.a_frame, self.c_frame, self.front_glass, self.rear_glass = a_frame, c_frame, front_glass, rear_glass
        self.crown, self.crease, self.lean, self.flare, self.arch = crown, crease, lean, flare, arch
        self.bow, self.end_round, self.open_bed, self.pillar_w = bow, end_round, open_bed, pillar_w
        self.hw, self.half = width / 2, length / 2
        self.y_a, self.y_a2, self.y_c2, self.y_c, self.belt, self.roof = glass
        self._zt = _smooth_line(top, 0.14)
        ya, ya2, yc2, yc = glass[:4]
        za, zc = self._zt(ya), self._zt(yc)
        rf = self.roof + 0.055
        ln = yc2 - ya2
        pts = [(ya, za), (ya + (ya2 - ya) * 0.55, za + (rf - za) * 0.60), (ya2, rf - 0.045), (ya2 + ln * 0.22, rf - 0.008),
               (ya2 + ln * 0.5, rf), (yc2 - ln * 0.15, rf - 0.018), (yc2, rf - 0.055),
               (yc2 + (yc - yc2) * 0.5, zc + (rf - zc) * 0.54), (yc, zc)]
        self._zr = _smooth_line(pts, min(0.09, max(0.02, abs(yc - yc2) * 0.35)))
        self.gw0 = self.hw_fn(0.5 * (ya + yc2), self.belt - 0.005) - gin

    def _end(self, y):
        c = max(0.0, self.ry - (self.half - abs(y))) / self.ry
        return 1.0 - math.sqrt(max(0.0, 1.0 - min(1.0, c) ** 2))

    def ztop(self, y):
        return self._zt(y) - self.end_round * self._end(y)

    def zbot(self, y):
        z = self.zb + 0.05 * self._end(y)
        for yc in (self.wf, self.wr):
            d = abs(y - yc) / (self.r + self.arch)
            if d < 1.0:
                z = max(z, self.zb + (self.r + self.arch) * math.sqrt(1.0 - d * d) * 0.95)
        return z

    def hw_fn(self, y, z):
        """Halbe Breite der Flanke: runde Ecken, eingezogener Schweller, Sicke, Radlaufkante, runde Schulter."""
        w = self.hw - self.rx * self._end(y)
        t = self._zt(y)
        zc = self.zb + self.crease * (self.belt - self.zb)
        if z < self.zb + 0.16:
            w -= 0.05 * (1.0 - max(0.0, z - self.zb) / 0.16) ** 2
        w -= self.lean * (z - zc) if z > zc else 0.05 * (zc - z)
        if z > t - 0.10:
            w -= 0.055 * (min(1.0, (z - (t - 0.10)) / 0.10)) ** 2.2
        if self.flare:
            for yc in (self.wf, self.wr):
                d = math.hypot(y - yc, (z - self.zb) / 0.95) - (self.r + self.arch)
                if -0.03 < d < 0.25:
                    w += self.flare * math.exp(-max(0.0, d) / 0.055)
        return max(w, 0.12)

    def gwf(self, z, y=None):
        """Halbe Breite der Kabine auf Höhe z (oben schmaler, an den Enden leicht eingezogen)."""
        t = max(0.0, min(1.2, (z - self.belt) / (self.roof - self.belt)))
        w = self.gw0 - self.tumble * (0.75 * t + 0.25 * t * t)
        if y is not None:
            m, half = 0.5 * (self.y_a2 + self.y_c2), 0.5 * (self.y_c - self.y_a)
            w -= 0.045 * max(0.0, abs(y - m) / half) ** 3
            w = min(w, self.hw_fn(y, self._zt(y)) - 0.012)
        return w

    def _levels(self, y):
        """Höhen an der Stelle y: Oberkante Flanke, Dachkante, Scheitel in der Mitte, Kabinenhöhe."""
        zt = max(self.ztop(y), self.zbot(y) + 0.02)
        zr = self._zr(y) if self.y_a < y < self.y_c else -1.0
        h = max(0.0, zr - zt)
        e = max(zt, zr - 0.05 * min(1.0, h / 0.2)) if h > 0 else zt
        c = max(zt + self.crown * (1.0 - self._end(y)), zr)
        return zt, e, c, h

    def top_z(self, x, y):
        """Höhe der Oberfläche (Haube, Dach, Scheibe) an einer Stelle."""
        zt, e, c, h = self._levels(y)
        w = self.gwf(e, y) if h > 0.0 else self.hw_fn(y, zt)
        u = min(1.0, abs(x) / max(0.05, w))
        return e + (c - e) * (1.0 - u * u)

    def front_y(self, x, z):
        return self._surf_y(x, z, -1)

    def rear_y(self, x, z):
        return self._surf_y(x, z, 1)

    def _surf_y(self, x, z, d):
        def inside(q):
            y = d * (self.half - q)
            top = self.ztop(y) + self.crown * (1 - self._end(y)) * (1 - min(1.0, abs(x) / self.hw) ** 2)
            return self.hw_fn(y, z) >= abs(x) and z <= top
        if inside(0.0):
            return d * self.half
        lo, hi = 0.0, 0.9
        for _ in range(24):
            m = 0.5 * (lo + hi)
            if inside(m):
                hi = m
            else:
                lo = m
        return d * (self.half - hi)

    def stations(self):
        s = set()
        h = self.half
        for k in range(8):                                      # Enden fein
            q = self.ry * (1.0 - math.cos(0.5 * math.pi * k / 7))
            s.update((-h + q, h - q))
        n = int(2 * (h - self.ry) / 0.13)
        for k in range(n + 1):
            s.add(-h + self.ry + 2 * (h - self.ry) * k / n)
        for yc in (self.wf, self.wr):
            for k in range(17):
                s.add(yc + (self.r + self.arch) * math.cos(math.pi * k / 16))
        ya, ya2, yc2, yc = self.y_a, self.y_a2, self.y_c2, self.y_c
        must = [ya, ya2, yc2, yc, -h, h]
        for a, b in ((ya, ya2), (yc, yc2)):
            must += [a + (b - a) * t for t in (0.05, 0.94)]
            s.update(a + (b - a) * t for t in (0.2, 0.35, 0.5, 0.65, 0.8))
        for y in self.pillars:
            must += [y - self.pillar_w, y + self.pillar_w]
        must += list(self.windows or ()) + list(self.open_bed or ())
        must = sorted(set(must))
        out = [must[0]] + [b for a, b in zip(must, must[1:]) if b - a > 0.0015]
        for y in sorted(s):
            if all(abs(y - q) > 0.016 for q in out):
                out.append(y)
        return sorted(q for q in out if -h - 1e-6 <= q <= h + 1e-6)

    def _frame(self, y):
        """Rahmenbreite über der Seitenscheibe (A-Säule, Dachholm, C-Säule), senkrecht gemessen."""
        if y < self.y_a2:
            return self.a_frame
        if y > self.y_c2:
            return self.c_frame
        t = (y - self.y_a2) / max(0.01, self.y_c2 - self.y_a2)
        return 0.05 + max(0.0, (self.a_frame - 0.05) * (1 - t * 5)) + max(0.0, (self.c_frame - 0.05) * (t * 5 - 4))

    def ring(self, y):
        zb = self.zbot(y)
        zt, e, c, h = self._levels(y)
        ws = self.hw_fn(y, zt)
        pts = [(self.hw_fn(y, zb + (zt - zb) * f), y, zb + (zt - zb) * f) for f in self.LV]
        if self.open_bed and y >= self.open_bed[0] - 1e-6:
            xg = ws - 0.05
        else:
            near = _step(self.y_a - 0.35, self.y_a, y) * (1 - _step(self.y_c, self.y_c + 0.35, y))
            xg = 0.93 * ws + (self.gwf(self.belt, y) - 0.93 * ws) * near
        xg = min(xg, ws - 0.008)
        if h > 0:
            z1 = min(e, zt + 0.030)
            z3 = max(z1, e - self._frame(y))
            pts.append((xg, y, zt))
            for z in (z1, 0.5 * (z1 + z3), z3, e):
                pts.append((min(xg, self.gwf(z, y)), y, z))
        else:
            zz = zt + (c - zt) * (1 - (xg / ws) ** 2)
            pts += [(xg, y, zz)] * 5
        xe = pts[-1][0]
        # Wölbung von Front- und Heckscheibe im Grundriss
        wv = _step(self.y_a - 0.55, self.y_a, y) * (1.0 - _step(self.y_a2, self.y_a2 + 0.6, y))
        wh = 0.0
        if self.y_c < self.half - 0.3:
            wh = (1.0 - _step(self.y_c, self.y_c + 0.3, y)) * _step(self.y_c2 - 0.6, self.y_c2, y)
        for u in self.UC:
            x = xe * u
            z = e + (c - e) * (1.0 - u * u) if h > 0 else zt + (c - zt) * (1.0 - (x / ws) ** 2)
            b = self.bow * (1 - u * u)
            pts.append((x, y - b * wv + 0.6 * b * wh, z))
        return [(-x, yy, z) for (x, yy, z) in pts[:-1]] + [pts[-1]] + list(reversed(pts[:-1]))

    def build(self, p, trim="Reifen", roof_role="Schornstein", pillar_role="Lack", snow=True, pane="Glas"):
        ys = self.stations()
        rings = [self.ring(y) for y in ys]
        nb = len(self.LV)
        w0, w1 = self.windows if self.windows else (self.y_a, self.y_c)
        total = len(rings[0]) - 1            # Flächen je Ring

        def role_at(k, i):
            j = min(i, total - 1 - i)        # auf die linke Hälfte spiegeln: 0 = unterste Fläche
            ym = 0.5 * (ys[k] + ys[k + 1])
            if j < nb:
                return "Lack"
            if self.open_bed and self.open_bed[0] < ym < self.open_bed[1]:
                return None
            if not self.y_a < ym < self.y_c:
                return "Lack"
            slope = ym < self.y_a2 or ym > self.y_c2
            if j == nb:                                        # Leiste unter den Scheiben
                return trim if w0 < ym < w1 else pillar_role
            if j in (nb + 1, nb + 2):
                if not w0 < ym < w1:
                    return pillar_role
                return "Reifen" if any(abs(ym - q) < self.pillar_w for q in self.pillars) else pane
            if j in (nb + 3, nb + 4):                          # Säulen und Dachholm
                return pillar_role if slope else roof_role
            if slope:
                front = ym < self.y_a2
                a, b = (self.y_a, self.y_a2) if front else (self.y_c, self.y_c2)
                if not (self.front_glass if front else self.rear_glass):
                    return pillar_role
                t = (ym - a) / (b - a)
                return "Reifen" if t < 0.05 else (pane if t < 0.94 else pillar_role)
            return roof_role
        faces, lay = _grid(p, rings, role_at, lambda front, i: "Lack")
        for f in faces:
            f[lay] = 1
        if snow:
            self.snow_cap(p)

    def snow_cap(self, p, y0=None, y1=None, h=0.022, un=0.86):
        """Schnee liegt als dünne Decke auf dem Dach; der Rand bleibt frei, damit man das Dach erkennt."""
        y0 = self.y_a2 + 0.10 if y0 is None else y0
        y1 = self.y_c2 - 0.10 if y1 is None else y1
        ny, nx = 18, 14
        rows = []
        for a in range(ny + 1):
            t = a / ny
            v = abs(2 * t - 1)
            wob = 0.025 * math.sin(a * 1.5 + 1.0)
            row = []
            for b in range(nx + 1):
                u = 2 * b / nx - 1
                y = y0 + (y1 - y0) * t + 0.10 * u * u * (1 if t < 0.5 else -1) * v ** 3
                w = (self.gwf(self.roof, y) * un + wob) * (1.0 - 0.10 * v ** 6)
                row.append((u * w, y, self.top_z(u * w, y) + (h if max(abs(u), v) < 0.99 else 0.005)))
            rows.append(row)
        p.sheet("Dach", rows)

    def hood_lines(self, p, y0, y1, x0, x1):
        """Haubenspalt: feine Linien von der Scheibe zu den Scheinwerfern."""
        for s in (-1, 1):
            pts = []
            for k in range(9):
                x, y = x0 + (x1 - x0) * k / 8, y0 + (y1 - y0) * k / 8
                pts.append((s * x, y, self.top_z(x, y) - 0.001))
            p.tube("Reifen", pts, [0.005] * 9, sides=4, smooth=False, tip=False)

    def wipers(self, p):
        f = self.gw0 / 0.75

        def at(x, t):
            y = self.y_a + (self.y_a2 - self.y_a) * t
            u = min(1.0, abs(x) / self.gw0)
            return (x, y - self.bow * (1 - u * u), self.top_z(x, y) + 0.012)
        for (xa, xb) in ((-0.62, -0.10), (0.02, 0.54)):
            _wiper(p, at(xa * f, 0.06), at(xb * f, 0.20))

    def door_info(self, name, y0, y1):
        """Maße der Vordertür für car_door_kit.py."""
        _CAR_DOORS.append(dict(name=name, hw_fn=self.hw_fn, gwf=self.gwf, y0=y0, y1=y1, zb=self.zb, belt=self.belt,
                               roof=self.roof, y_a=self.y_a, y_a2=self.y_a2, y_c=self.y_c, y_c2=self.y_c2,
                               roof_z=lambda y: self._levels(y)[1] - self._frame(y)))


# ===========================================================================
# Hülle für Kastenfahrzeuge (Bus, Fahrerhaus, Bahn)
# ===========================================================================
class _Hull:
    """rows = [(z, Einzug)] von unten bis zur Dachkante. Ecken im Grundriss mit Halbachsen rx/ry (vorn, hinten).
    rake_f/rake_r(z) = Neigung der Stirnseiten nach innen, arches = [(y, Radius, Mitte z)]."""

    def __init__(self, y0, y1, hw, rows, front=(0.45, 0.30), rear=(0.25, 0.15), rake_f=None, rake_r=None, rake_len=0.9,
                 arches=(), extra=(), crown=0.05, step=0.5):
        self.y0, self.y1, self.hw, self.rows = y0, y1, hw, rows
        self.front, self.rear, self.crown = front, rear, crown
        self.rf = rake_f or (lambda z: 0.0)
        self.rr = rake_r or (lambda z: 0.0)
        self.rake_len, self.arches = rake_len, arches
        must = {y0, y1, y0 + front[1], y1 - rear[1]} | set(extra)
        soft = set()
        for k in range(8):
            t = 1.0 - math.cos(0.5 * math.pi * k / 7)
            soft.update((y0 + front[1] * t, y1 - rear[1] * t))
        for (yc, rad, zc) in arches:
            soft.update(yc + rad * math.cos(math.pi * k / 16) for k in range(17))
        n = max(2, int((y1 - y0) / step))
        soft.update(y0 + (y1 - y0) * k / n for k in range(n + 1))
        ys = sorted(must)
        for y in sorted(soft):
            if all(abs(y - q) > 0.012 for q in ys):
                ys.append(y)
        self.ys = sorted(q for q in ys if y0 - 1e-6 <= q <= y1 + 1e-6)

    def _corner(self, y):
        for (rx, ry), q in ((self.front, y - self.y0), (self.rear, self.y1 - y)):
            if q < ry:
                return rx * (1.0 - math.sqrt(max(0.0, 1.0 - ((ry - q) / ry) ** 2)))
        return 0.0

    def _inset(self, z):
        return _lerp_pts(self.rows, z)

    def hw_at(self, y, z):
        return self.hw - self._inset(z) - self._corner(y)

    def _shift(self, y, z):
        return self.rf(z) * max(0.0, 1.0 - (y - self.y0) / self.rake_len) - self.rr(z) * max(0.0, 1.0 - (self.y1 - y) / self.rake_len)

    def _surf(self, x, z, d):
        (rx, ry), end = (self.front, self.y0) if d < 0 else (self.rear, self.y1)
        flat = self.hw - self._inset(z) - rx
        c = max(0.0, abs(x) - flat) / rx
        q = ry * (1.0 - math.sqrt(max(0.0, 1.0 - min(1.0, c) ** 2)))
        y = end - d * q
        return y + self._shift(y, z)

    def front_y(self, x, z):
        return self._surf(x, z, -1)

    def rear_y(self, x, z):
        return self._surf(x, z, 1)

    def build(self, p, side_role, cap_role, roof_role="Schornstein"):
        """side_role(y, j) und cap_role(vorn?, j): j = Band zwischen rows[j] und rows[j+1]."""
        UC = (0.86, 0.6, 0.3, 0.0)
        z_floor = self.rows[0][0]
        rings = []
        for y in self.ys:
            cut = z_floor
            for (yc, rad, zc) in self.arches:
                d = abs(y - yc) / rad
                if d < 1.0:
                    cut = max(cut, zc + rad * math.sqrt(1.0 - d * d))
            pts = []
            for (z, ins) in self.rows:
                zz = max(z, cut)
                w = self.hw_at(y, zz)
                pts.append((w, y + self._shift(y, zz), zz))
            xe, _, ze = pts[-1]
            e = 1.0 - self._corner(y) / max(self.front[0], self.rear[0])
            for u in UC:
                pts.append((xe * u, y + self._shift(y, ze), ze + self.crown * (1 - u * u) * max(0.0, e)))
            rings.append([(-x, yy, z) for (x, yy, z) in pts[:-1]] + [pts[-1]] + list(reversed(pts[:-1])))
        nr = len(self.rows) - 1
        total = len(rings[0]) - 1

        def role_at(k, i):
            j = min(i, total - 1 - i)
            return side_role(0.5 * (self.ys[k] + self.ys[k + 1]), j) if j < nr else roof_role
        faces, lay = _grid(p, rings, role_at, lambda front, i: cap_role(front, i) if i < nr else roof_role)
        for f in faces:
            f[lay] = 1

    def snow_cap(self, p, y0, y1, h=0.025, margin=0.16):
        ze = self.rows[-1][0]
        xe = self.hw - self.rows[-1][1]
        ny, nx = max(6, int((y1 - y0) / 0.5)), 6
        rows = []
        for a in range(ny + 1):
            v = abs(2 * a / ny - 1)
            row = []
            for b in range(nx + 1):
                u = 2 * b / nx - 1
                w = xe - margin + 0.03 * math.sin(a * 2.1 + 0.7)
                x = u * w
                y = y0 + (y1 - y0) * a / ny
                z = ze + self.crown * (1 - (x / xe) ** 2)
                row.append((x, y, z + (h if max(abs(u), v) < 0.99 else -0.008)))
            rows.append(row)
        p.sheet("Dach", rows)
