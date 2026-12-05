# TinyTown – Garten-Anbauten (Spielplatz, Fußballplatz, Wintergarten, Eisbahn, Schneespaß,
# Gemüsegarten, Pavillon, Weihnachtsmarkt) als detaillierte Miniatur-Modelle.
#
# Wird von make_kit.py mit exec() geladen und nutzt dessen Baukasten (Piece, role, fir_sprig ...).
# Maße in Metern. Blender: X rechts, Z oben, Vorderseite zeigt nach -Y. Ursprung = Mitte unten.
# Schnee wird nicht modelliert (der Shader legt ihn auf alles, was nach oben zeigt).
#
# Rollen (Farben kommen im Spiel aus den Paletten der Familie "Garten"):
#   Rahmen = weiß lackiert, Fachwerk = Naturholz, Wand = Holzbretter (gebeizt), Stamm = dunkles Holz/Erde,
#   Akzent/Laden/Markise = Farbe der Variante, Markise2 = Creme, Schild = Seil/Netz, Stein, Sockel = Sand,
#   Kasten = Terrakotta, Laub/Laub2 = Pflanzen, Bluete = Früchte, Leuchte = leuchtet, Metall, Glas, Dach.


def _m(x, y, z, rz=0.0, rx=0.0, ry=0.0):
    return (Matrix.Translation((x, y, z)) @ Matrix.Rotation(rz, 4, "Z") @ Matrix.Rotation(ry, 4, "Y")
            @ Matrix.Rotation(rx, 4, "X"))


def beam(p, role_name, a, b, w, h=None):
    """Kantholz von a nach b (Querschnitt w x h), oben bleibt oben."""
    a, b = Vector(a), Vector(b)
    d = b - a
    length = d.length
    if length < 1e-5:
        return
    h = w if h is None else h
    x_axis = d.normalized()
    up = UP if abs(x_axis.dot(UP)) < 0.95 else Vector((0, 1, 0))
    y_axis = up.cross(x_axis).normalized()
    z_axis = x_axis.cross(y_axis)
    rot = Matrix((x_axis, y_axis, z_axis)).transposed().to_4x4()
    p.box_m(role_name, Matrix.Translation((a + b) / 2) @ rot, length, w, h)


def shingles(p, role_name, x0, x1, y0, z0, y1, z1, rows, thick=0.025, side_x=False):
    """Schindelreihen auf einer schrägen Dachfläche von der Traufe (y0, z0) zum First (y1, z1)."""
    for i in range(rows):
        t0 = i / rows
        t1 = min(1.0, (i + 1.35) / rows)
        ya, za = y0 + (y1 - y0) * t0, z0 + (z1 - z0) * t0
        yb, zb = y0 + (y1 - y0) * t1, z0 + (z1 - z0) * t1
        n = Vector((0.0, -(zb - za), (yb - ya))).normalized()
        if n.z < 0:
            n = -n
        off = n * (thick * (i % 2 + 1))
        pts = [(x0, ya + off.y, za + off.z), (x1, ya + off.y, za + off.z), (x1, yb + off.y, zb + off.z),
               (x0, yb + off.y, zb + off.z)]
        if side_x:
            pts = [(q[1], q[0], q[2]) for q in pts]
        p.polygon(role_name, pts, up_hint=UP)
        # Stirnkante der Reihe (Dicke sichtbar)
        lo = [(x0, ya, za), (x1, ya, za), (x1, ya + off.y, za + off.z), (x0, ya + off.y, za + off.z)]
        if side_x:
            lo = [(q[1], q[0], q[2]) for q in lo]
        p.polygon(role_name, lo)


def chain(p, a, b, links=10, r=0.012):
    """Kette aus abwechselnd gedrehten Gliedern."""
    a, b = Vector(a), Vector(b)
    for i in range(links):
        t0, t1 = i / links, (i + 1) / links
        pa, pb = a.lerp(b, t0), a.lerp(b, t1)
        mid = (pa + pb) / 2
        off = Vector((r * 0.8, 0, 0)) if i % 2 else Vector((0, r * 0.8, 0))
        p.rod("Metall", pa + off * 0.2, mid + off, r * 0.45, segments=4)
        p.rod("Metall", mid + off, pb + off * 0.2, r * 0.45, segments=4)


def lamp_bulbs(p, pts, r=0.03):
    for q in pts:
        p.ball("Leuchte", q[0], q[1], q[2], r, subdiv=1)


def sag(a, b, n, depth):
    a, b = Vector(a), Vector(b)
    return [a.lerp(b, i / n) - UP * (depth * math.sin(math.pi * i / n)) for i in range(n + 1)]


# ===========================================================================
# Fußballplatz
# ===========================================================================
def make_goal(name, w, h, d):
    """Fußballtor mit runden Pfosten, Netzbügeln und Netz aus Schnüren. Öffnung nach -Y."""
    p = Piece(name)
    r = 0.06 if w > 4 else 0.045
    hw = w / 2
    for s in (-1, 1):
        p.cyl("Rahmen", 0.0, h + r, r, r, 14, x=s * hw)
    p.rod("Rahmen", (-hw - r * 0.6, 0, h), (hw + r * 0.6, 0, h), r, segments=14)
    yb = d * 0.45            # Netzbügel oben hinten
    zb = h * 0.88
    for s in (-1, 1):
        x = s * hw
        p.tube("Metall", [(x, 0.02, h - 0.05), (x, yb * 0.6, h - 0.02), (x, yb, zb), (x, d * 0.8, zb * 0.45),
                          (x, d, 0.03)], [0.022] * 5, sides=6, tip=False)
        p.rod("Metall", (x, 0.0, 0.03), (x, d, 0.03), 0.025, segments=6)
    p.rod("Metall", (-hw, d, 0.03), (hw, d, 0.03), 0.025, segments=6)
    p.rod("Metall", (-hw, yb, zb), (hw, yb, zb), 0.018, segments=6)
    # Netz
    step = 0.2 if w > 4 else 0.16
    nr = 0.007
    nx = max(2, int(w / step))
    def back(t):  # von oben hinten (yb, zb) zum Boden (d, 0)
        return yb + (d - yb) * t, zb * (1 - t) + 0.03 * t
    for i in range(nx + 1):
        x = -hw + w * i / nx
        p.rod("Schild", (x, 0.0, h), (x, yb, zb), nr, segments=3, smooth=False)
        p.rod("Schild", (x, yb, zb), (x, d, 0.03), nr, segments=3, smooth=False)
    ntop = max(2, int(math.hypot(yb, h - zb) / step))
    for k in range(1, ntop + 1):
        t = k / ntop
        y, z = yb * t, h + (zb - h) * t
        p.rod("Schild", (-hw, y, z), (hw, y, z), nr, segments=3, smooth=False)
    nback = max(2, int(math.hypot(d - yb, zb) / step))
    for k in range(1, nback + 1):
        y, z = back(k / nback)
        p.rod("Schild", (-hw, y, z), (hw, y, z), nr, segments=3, smooth=False)
    # Seitennetze
    for s in (-1, 1):
        x = s * hw
        ny = max(2, int(d / step))
        for i in range(1, ny + 1):
            y = d * i / ny
            if y <= yb:
                ztop = h + (zb - h) * (y / yb)
            else:
                ztop = zb * (1 - (y - yb) / (d - yb)) + 0.03
            p.rod("Schild", (x, y, 0.03), (x, y, max(0.04, ztop)), nr, segments=3, smooth=False)
        nz = max(2, int(h / step))
        for k in range(1, nz):
            z = h * k / nz
            if z <= zb:
                yend = d - (d - yb) * (z / zb)
            else:
                yend = yb * (h - z) / (h - zb)
            p.rod("Schild", (x, 0.0, z), (x, yend, z), nr, segments=3, smooth=False)
    return p.build(bevel=0.0)


def make_floodlight(name):
    """Flutlichtmast: Betonfuß, konischer Stahlmast, Steigleiter mit Rückenschutz, vier Strahler.
    Strahler zeigen nach -Y und schräg nach unten. Lichtpunkt etwa (0, -0.5, 8.9)."""
    p = Piece(name)
    p.cyl("Stein", 0.0, 0.25, 0.5, 0.45, 16)
    p.cyl("Metall", 0.25, 0.30, 0.34, 0.34, 8)
    for k in range(8):                                                    # Ankerschrauben
        a = 2 * math.pi * (k + 0.5) / 8
        p.cyl("Metall", 0.30, 0.36, 0.025, 0.025, 6, x=math.cos(a) * 0.28, y=math.sin(a) * 0.28)
    p.lathe("Metall", [(0.17, 0.30), (0.15, 0.6), (0.10, 8.55), (0.12, 8.6), (0.0, 8.62)], segments=14)
    # Leiter auf der Rückseite (+Y) mit Rückenbügeln
    for s in (-1, 1):
        p.rod("Metall", (s * 0.2, 0.2, 0.6), (s * 0.2, 0.2, 8.4), 0.014, segments=4)
    for k in range(26):
        z = 0.9 + k * 0.29
        p.rod("Metall", (-0.2, 0.2, z), (0.2, 0.2, z), 0.01, segments=4)
    for k in range(8):
        z = 2.8 + k * 0.75
        arc = [(0.25 * math.cos(a), 0.2 + 0.32 * math.sin(a), z) for a in [math.pi * i / 8 for i in range(9)]]
        p.tube("Metall", arc, [0.01] * len(arc), sides=4, tip=False)
    for a in (0.0, math.pi / 2, math.pi):
        p.rod("Metall", (0.25 * math.cos(a), 0.2 + 0.32 * math.sin(a), 2.8),
              (0.25 * math.cos(a), 0.2 + 0.32 * math.sin(a), 8.05), 0.008, segments=4)
    # Plattform und Rahmen für die Strahler
    p.box("Metall", -1.0, -0.35, 8.55, 1.0, 0.35, 8.6)
    for x in (-1.0, 1.0):
        p.rod("Metall", (x, -0.35, 8.6), (x, -0.35, 9.6), 0.02, segments=4)
        p.rod("Metall", (x, 0.35, 8.6), (x, 0.35, 9.1), 0.015, segments=4)
    for z in (9.05, 9.6):
        p.rod("Metall", (-1.0, -0.35, z), (1.0, -0.35, z), 0.025, segments=6)
    p.rod("Metall", (-1.0, 0.35, 9.1), (1.0, 0.35, 9.1), 0.015, segments=4)
    for x in (-1.0, -0.5, 0.0, 0.5, 1.0):
        p.rod("Metall", (x, 0.35, 8.6), (x, 0.35, 9.1), 0.008, segments=4)
    # Vier Strahler in zwei Reihen, nach unten geneigt
    for (x, z) in ((-0.5, 8.85), (0.5, 8.85), (-0.5, 9.35), (0.5, 9.35)):
        m = _m(x, -0.55, z, rx=math.radians(-25))
        p.box_m("Metall", m @ Matrix.Translation((0, 0.12, 0)), 0.62, 0.24, 0.42)   # Gehäuse
        p.box_m("Leuchte", m @ Matrix.Translation((0, -0.005, 0)), 0.54, 0.02, 0.34)  # Glas
        p.box_m("Metall", m @ Matrix.Translation((0, -0.06, 0.2)), 0.64, 0.14, 0.02)  # Blendschirm
        for s in (-1, 1):
            p.box_m("Metall", m @ Matrix.Translation((s * 0.33, 0.12, 0)), 0.03, 0.1, 0.12)
        p.rod("Metall", (x, -0.35, z), (x, -0.5, z), 0.02, segments=4)
    p.box("Metall", -0.18, -0.26, 1.2, 0.18, -0.14, 1.6)                     # Schaltkasten
    return p.build(bevel=0.004)


def make_stand(name, width=6.0):
    """Tribüne: drei Betonstufen mit Einzelsitzen, Geländer, Treppe und Vordach auf Stahlstützen.
    Zuschauer schauen nach -Y."""
    p = Piece(name)
    hw = width / 2
    tiers = 3
    depth = 0.8
    rise = 0.42
    for k in range(tiers):
        y0 = k * depth
        p.box("Stein", -hw, y0, 0.0, hw, tiers * depth, (k + 1) * rise)
        p.box("Stein", -hw, y0 - 0.02, (k + 1) * rise - 0.05, hw, y0 + 0.04, (k + 1) * rise)  # Kante
    # Einzelsitze mit Lehne
    n = int(width / 0.52)
    for k in range(tiers):
        z = (k + 1) * rise
        yc = k * depth + 0.38
        for i in range(n):
            x = -hw + 0.3 + i * (width - 0.6) / (n - 1)
            if abs(x) < 0.4:
                continue  # Treppe in der Mitte
            p.box("Metall", x - 0.03, yc - 0.03, z, x + 0.03, yc + 0.03, z + 0.3)
            p.box_m("Laden", _m(x, yc - 0.02, z + 0.33, rx=math.radians(-6)), 0.42, 0.38, 0.05)
            p.box_m("Laden", _m(x, yc + 0.2, z + 0.58, rx=math.radians(12)), 0.42, 0.04, 0.42)
    # Treppe in der Mitte mit Handlauf
    for k in range(tiers * 2):
        z = (k + 1) * rise / 2
        p.box("Stein", -0.35, k * depth / 2 - 0.4, 0.0, 0.35, tiers * depth, z)
    for s in (-1, 1):
        x = s * 0.38
        p.rod("Metall", (x, -0.4, 1.0), (x, tiers * depth - 0.2, tiers * rise + 0.95), 0.022, segments=6)
        for k in range(4):
            t = k / 3
            yy = -0.4 + (tiers * depth - 0.2 + 0.4) * t
            zz = rise / 2 + (tiers * rise - rise / 2) * t
            p.rod("Metall", (x, yy, zz), (x, yy, zz + 0.95 - 0.05 * t), 0.015, segments=4)
    # Geländer vorne und an den Seiten
    p.rod("Metall", (-hw, -0.02, rise + 0.95), (-0.45, -0.02, rise + 0.95), 0.02, segments=6)
    p.rod("Metall", (0.45, -0.02, rise + 0.95), (hw, -0.02, rise + 0.95), 0.02, segments=6)
    for i in range(int(width / 0.12) + 1):
        x = -hw + i * 0.12
        if abs(x) < 0.45:
            continue
        p.rod("Metall", (x, -0.02, rise), (x, -0.02, rise + 0.95), 0.007, segments=3, smooth=False)
    for s in (-1, 1):
        x = s * hw
        p.rod("Metall", (x, -0.02, rise + 0.95), (x, tiers * depth, tiers * rise + 0.95), 0.02, segments=6)
    # Rückwand aus Brettern mit Werbebanden-Streifen
    p.box("Wand", -hw, tiers * depth, 0.0, hw, tiers * depth + 0.08, tiers * rise + 1.4)
    p.box("Akzent", -hw, tiers * depth - 0.01, tiers * rise + 0.95, hw, tiers * depth + 0.09, tiers * rise + 1.25)
    # Vordach auf Stahlstützen (Kragträger)
    top = tiers * rise + 2.6
    yb = tiers * depth + 0.05
    for i in range(4):
        x = -hw + 0.2 + i * (width - 0.4) / 3
        p.box("Metall", x - 0.06, yb, 0.0, x + 0.06, yb + 0.12, top + 0.1)
        beam(p, "Metall", (x, yb, top + 0.05), (x, -0.7, top - 0.35), 0.08, 0.14)
        beam(p, "Metall", (x, yb, top - 0.9), (x, yb - 1.2, top - 0.12), 0.05, 0.06)
    slope = math.atan2(0.4, yb + 0.7)
    p.box_m("Dach", Matrix.Translation((0, (yb - 0.7) / 2, top - 0.08)) @ Matrix.Rotation(-slope, 4, "X"),
            width + 0.3, yb + 0.9, 0.06)
    p.box_m("Akzent", Matrix.Translation((0, -0.78, top - 0.42)), width + 0.32, 0.05, 0.22)   # Blende vorne
    return p.build(bevel=0.005)


def make_board(name, length=2.0, h=0.95):
    """Bande: weiße Platten zwischen Pfosten, unten farbige Trittleiste, oben runde Abdeckung."""
    p = Piece(name)
    hl = length / 2
    p.box("Rahmen", -hl, -0.025, 0.04, hl, 0.025, h - 0.05)
    p.box("Akzent", -hl, -0.035, 0.0, hl, 0.035, 0.18)
    p.rod("Akzent", (-hl, 0, h - 0.04), (hl, 0, h - 0.04), 0.04, segments=8)
    for x in (-hl + 0.04, hl - 0.04):
        p.box("Metall", x - 0.04, 0.025, 0.0, x + 0.04, 0.09, h - 0.02)
        p.box("Metall", x - 0.12, 0.09, 0.0, x + 0.12, 0.35, 0.03)
        beam(p, "Metall", (x, 0.08, h * 0.7), (x, 0.32, 0.03), 0.03)
    return p.build(bevel=0.004)


def make_corner_flag(name):
    p = Piece(name)
    p.cyl("Rahmen", 0.0, 1.55, 0.018, 0.016, 8)
    p.ball("Metall", 0, 0, 1.56, 0.022, subdiv=1)
    rows = []
    for i in range(5):
        x = 0.02 + 0.4 * i / 4
        wave = 0.05 * math.sin(i * 1.4)
        rows.append([(x, wave, 1.52), (x, wave, 1.24 + 0.02 * i)])
    p.sheet("Akzent", rows, up_hint=Vector((0, -1, 0)))
    return p.build()


def make_bench(name, length=1.7):
    """Parkbank: gusseiserne Seitenteile mit Armlehne, Holzlatten für Sitz und Lehne. Sitzt nach -Y."""
    p = Piece(name)
    hl = length / 2
    for x in (-hl + 0.08, 0.0, hl - 0.08):
        side = x != 0.0
        p.tube("Metall", [(x, -0.26, 0.0), (x, -0.25, 0.2), (x, -0.22, 0.42)], [0.024, 0.02, 0.02], sides=6, tip=False)
        p.tube("Metall", [(x, 0.22, 0.0), (x, 0.18, 0.25), (x, 0.17, 0.42), (x, 0.24, 0.65), (x, 0.32, 0.86)],
               [0.024, 0.02, 0.02, 0.018, 0.016], sides=6, tip=False)
        p.rod("Metall", (x, -0.24, 0.41), (x, 0.19, 0.41), 0.018, segments=6)
        if side:
            arm = [(x, 0.2, 0.62), (x, 0.0, 0.66), (x, -0.22, 0.64), (x, -0.27, 0.6),
                   (x, -0.26, 0.55), (x, -0.22, 0.56)]
            p.tube("Metall", arm, [0.02] * len(arm), sides=6, tip=False)
            p.rod("Metall", (x, -0.22, 0.42), (x, -0.24, 0.6), 0.016, segments=6)
            p.tube("Metall", [(x, -0.25, 0.1), (x, -0.05, 0.22), (x, 0.18, 0.12)], [0.012] * 3, sides=4, tip=False)
    for i in range(5):
        y = -0.24 + i * 0.1
        p.box("Fachwerk", -hl, y, 0.42, hl, y + 0.075, 0.455)
    for i in range(3):
        t = 0.2 + i * 0.25
        y = 0.18 + 0.13 * t * 1.2
        z = 0.5 + 0.36 * t * 1.2
        p.box_m("Fachwerk", _m(0, y, z, rx=math.radians(70)), length, 0.09, 0.035)
    return p.build(bevel=0.004)


# ===========================================================================
# Wintergarten und Gewächshaus
# ===========================================================================
def glasshouse(p, w, d, h, bay=0.62, plinth=0.45, frame="Rahmen", roof_pitch=35.0, door=True, ornate=True):
    """Gläserner Anbau: Sockel, Sprossen, Riegel, Glas, Gesims und Walm-Glasdach mit Sprossen."""
    hw, hd = w / 2, d / 2
    p.box("Stein", -hw, -hd, 0.0, hw, hd, plinth)
    p.box("Stein", -hw - 0.05, -hd - 0.05, plinth, hw + 0.05, hd + 0.05, plinth + 0.06)
    if ornate:
        p.box("Stein", -hw - 0.03, -hd - 0.03, 0.0, hw + 0.03, hd + 0.03, 0.1)
    z0 = plinth + 0.06
    # Glasflächen (leicht nach innen versetzt)
    g = 0.012
    p.box("Glas", -hw + 0.03, -hd + 0.03 - g, z0, hw - 0.03, -hd + 0.03 + g, h)
    p.box("Glas", -hw + 0.03, hd - 0.03 - g, z0, hw - 0.03, hd - 0.03 + g, h)
    p.box("Glas", -hw + 0.03 - g, -hd + 0.03, z0, -hw + 0.03 + g, hd - 0.03, h)
    p.box("Glas", hw - 0.03 - g, -hd + 0.03, z0, hw - 0.03 + g, hd - 0.03, h)
    t = 0.045
    # Pfosten
    for (ax, length, fixed, is_x) in ((w, w, -hd, True), (w, w, hd, True), (d, d, -hw, False), (d, d, hw, False)):
        n = max(2, round(length / bay))
        for i in range(n + 1):
            c = -length / 2 + length * i / n
            tt = 0.075 if i in (0, n) else t
            if is_x:
                p.box(frame, c - tt / 2, fixed - tt / 2, z0, c + tt / 2, fixed + tt / 2, h)
            else:
                p.box(frame, fixed - tt / 2, c - tt / 2, z0, fixed + tt / 2, c + tt / 2, h)
        for z in (z0 + 0.02, z0 + 0.55, h - 0.55):
            zz = 0.03 if z > z0 + 0.1 else 0.06
            if is_x:
                p.box(frame, -length / 2, fixed - 0.035, z - zz / 2, length / 2, fixed + 0.035, z + zz / 2)
            else:
                p.box(frame, fixed - 0.035, -length / 2, z - zz / 2, fixed + 0.035, length / 2, z + zz / 2)
        if ornate:  # Bogen-Zierleisten in jedem Feld oben
            for i in range(n):
                c0 = -length / 2 + length * i / n
                c1 = -length / 2 + length * (i + 1) / n
                pts = []
                for k in range(7):
                    a = math.pi * k / 6
                    u = (c0 + c1) / 2 - math.cos(a) * (c1 - c0) / 2 * 0.9
                    zz = h - 0.55 + math.sin(a) * 0.32
                    off = -0.02 if fixed < 0 else 0.02
                    pts.append((u, fixed + off, zz) if is_x else (fixed + off, u, zz))
                p.tube(frame, pts, [0.012] * 7, sides=4, tip=False)
    # Gesims
    p.box(frame, -hw - 0.07, -hd - 0.07, h, hw + 0.07, hd + 0.07, h + 0.08)
    p.box(frame, -hw - 0.1, -hd - 0.1, h + 0.08, hw + 0.1, hd + 0.1, h + 0.13)
    # Walm-Glasdach
    zt = h + 0.13
    rh = hd * math.tan(math.radians(roof_pitch))
    rx = max(0.0, hw - hd)
    zr = zt + rh
    e = 0.1
    corners = [(-hw - e, -hd - e), (hw + e, -hd - e), (hw + e, hd + e), (-hw - e, hd + e)]
    ridge_a, ridge_b = (-rx, 0.0, zr), (rx, 0.0, zr)
    p.polygon("Glas", [(corners[0][0], corners[0][1], zt), (corners[1][0], corners[1][1], zt), ridge_b, ridge_a], up_hint=UP)
    p.polygon("Glas", [(corners[2][0], corners[2][1], zt), (corners[3][0], corners[3][1], zt), ridge_a, ridge_b], up_hint=UP)
    p.polygon("Glas", [(corners[1][0], corners[1][1], zt), (corners[2][0], corners[2][1], zt), ridge_b], up_hint=UP)
    p.polygon("Glas", [(corners[3][0], corners[3][1], zt), (corners[0][0], corners[0][1], zt), ridge_a], up_hint=UP)
    # Sprossen im Dach
    n = max(2, round(w / bay))
    for i in range(n + 1):
        x = -hw - e + (w + 2 * e) * i / n
        xr = max(-rx, min(rx, x))
        for s in (-1, 1):
            p.rod(frame, (x, s * (hd + e), zt + 0.02), (xr, 0.0, zr), 0.022, segments=4, smooth=False)
    for s in (-1, 1):
        p.rod(frame, (s * (hw + e), 0.0, zt + 0.02), (s * rx, 0.0, zr), 0.022, segments=4, smooth=False)
        for s2 in (-1, 1):
            p.rod(frame, (s * (hw + e), s2 * (hd + e), zt + 0.02), (s * rx, 0.0, zr), 0.03, segments=4, smooth=False)
    p.rod(frame, (-rx - 0.05, 0, zr + 0.02), (rx + 0.05, 0, zr + 0.02), 0.04, segments=6)
    if ornate:  # Firstkamm aus Gusseisen und Spitzen an den Enden
        k = max(2, int((2 * rx + 0.1) / 0.16))
        for i in range(k + 1):
            x = -rx + 2 * rx * i / k if k else 0.0
            p.rod("Metall", (x, 0, zr + 0.04), (x, 0, zr + 0.16), 0.008, segments=4)
            p.ball("Metall", x, 0, zr + 0.17, 0.018, subdiv=1)
        if rx > 0.05:
            p.tube("Metall", [(-rx, 0, zr + 0.12), (0, 0, zr + 0.14), (rx, 0, zr + 0.12)], [0.008] * 3, sides=4, tip=False)
        for x in (-rx, rx):
            p.lathe("Metall", [(0.0, zr), (0.05, zr + 0.04), (0.035, zr + 0.12), (0.06, zr + 0.18),
                               (0.02, zr + 0.3), (0.01, zr + 0.45), (0.0, zr + 0.48)], segments=8, x=x)
    # Tür vorne (-Y) in der Mitte
    if door:
        dw = 0.48
        y = -hd - 0.03
        for x in (-dw, 0.0, dw):
            p.box(frame, x - 0.04, y - 0.03, z0, x + 0.04, y + 0.01, 2.15 + z0 - 0.4)
        p.box(frame, -dw - 0.06, y - 0.04, 2.15 + z0 - 0.4, dw + 0.06, y + 0.01, 2.27 + z0 - 0.4)
        for s in (-1, 1):
            p.panel(frame, s * dw if s < 0 else 0.03, -0.03 if s < 0 else dw, z0 + 0.05, z0 + 0.6, y, y - 0.025, 0.05)
            p.ball("Metall", s * 0.08, y - 0.06, z0 + 0.95, 0.025, subdiv=1)
        for k in range(3):  # Stufen
            p.box("Stein", -dw - 0.15 + k * 0.05, -hd - 0.35 - 0.3 * (2 - k) / 2 - 0.05, 0.0,
                  dw + 0.15 - k * 0.05, -hd, (k + 1) * plinth / 3 + 0.02)
    return zr


def potted_plant(p, x, y, z, size, rnd, fruit=True):
    """Kübelpflanze: Terrakotta-Topf, Stamm, buschige Krone, Früchte."""
    p.lathe("Kasten", [(0.0, z), (size * 0.18, z), (size * 0.22, z + size * 0.3), (size * 0.26, z + size * 0.32),
                       (size * 0.26, z + size * 0.38), (0.0, z + size * 0.38)], segments=12, x=x, y=y)
    p.cyl("Stamm", z + size * 0.36, z + size * 0.39, size * 0.22, size * 0.22, 10, x=x, y=y)
    p.rod("Stamm", (x, y, z + size * 0.38), (x, y, z + size * 0.95), size * 0.03, segments=5)
    for k in range(9):
        a = rnd.uniform(0, 2 * math.pi)
        rr = rnd.uniform(0.05, 0.22) * size
        zz = z + size * rnd.uniform(0.95, 1.4)
        p.ball("Laub" if k % 2 else "Laub2", x + math.cos(a) * rr, y + math.sin(a) * rr, zz,
               size * rnd.uniform(0.13, 0.2), subdiv=2)
    if fruit:
        for k in range(7):
            a = rnd.uniform(0, 2 * math.pi)
            p.ball("Bluete", x + math.cos(a) * size * 0.28, y + math.sin(a) * size * 0.28,
                   z + size * rnd.uniform(1.0, 1.35), size * 0.045, subdiv=1)


def palm(p, x, y, z, height, rnd):
    p.lathe("Kasten", [(0.0, z), (0.2, z), (0.25, z + 0.35), (0.28, z + 0.38), (0.0, z + 0.38)], segments=12, x=x, y=y)
    pts = [(x + 0.03 * math.sin(i), y, z + 0.38 + height * i / 6) for i in range(7)]
    p.tube("Stamm", pts, [0.07 - 0.005 * i for i in range(7)], sides=6, tip=False)
    for k in range(7):
        a = 2 * math.pi * k / 7 + rnd.uniform(-0.2, 0.2)
        fir_sprig(p, pts[-1], (math.cos(a), math.sin(a), 0.35), 0.75, 0.28, droop=0.55, segs=5, rnd=rnd)


def make_orangery(name, w, d, h, seed):
    """Wintergarten (Orangerie): Glasbau mit Zierbögen, Walm-Glasdach mit Firstkamm, Doppeltür,
    innen Fliesenboden, Kübelpflanzen, Palme, Tisch mit Stühlen und Hängelampen (leuchten nachts)."""
    rnd = random.Random(seed)
    p = Piece(name)
    zr = glasshouse(p, w, d, h)
    hw, hd = w / 2, d / 2
    z0 = 0.51
    # Fliesenboden im Schachbrett: heller Grund (Akzent) mit Terrakotta-Fliesen (Kasten), beides "drinnen"
    p.box("Akzent", -hw + 0.06, -hd + 0.06, z0 - 0.004, hw - 0.06, hd - 0.06, z0 + 0.004)
    n = int(w / 0.4)
    m = int(d / 0.4)
    for i in range(n):
        for j in range(m):
            if (i + j) % 2 == 0:
                x0 = -hw + 0.06 + i * (w - 0.12) / n
                y0 = -hd + 0.06 + j * (d - 0.12) / m
                p.box("Kasten", x0, y0, z0, x0 + (w - 0.12) / n, y0 + (d - 0.12) / m, z0 + 0.01)
    # Pflanzen an den Wänden
    for x in (-hw + 0.35, hw - 0.35):
        potted_plant(p, x, hd - 0.35, z0, 1.0, rnd)
        potted_plant(p, x, -hd + 0.4, z0, 0.75, rnd)
    if w > 4:
        palm(p, 0.0, hd - 0.45, z0, 1.3, rnd)
        potted_plant(p, -0.9, hd - 0.35, z0, 0.8, rnd, fruit=False)
        potted_plant(p, 0.9, hd - 0.35, z0, 0.8, rnd, fruit=False)
    # Bistrotisch mit zwei Stühlen
    tx = -0.25 if w > 4 else 0.0
    p.lathe("Laden", [(0.18, z0), (0.18, z0 + 0.02), (0.03, z0 + 0.05), (0.025, z0 + 0.7), (0.0, z0 + 0.7)],
            segments=10, x=tx, y=0.05)
    p.cyl("Laden", z0 + 0.7, z0 + 0.73, 0.3, 0.3, 16, x=tx, y=0.05)
    p.ball("Bluete", tx, 0.05, z0 + 0.78, 0.05, subdiv=1)   # Obstschale
    for s in (-1, 1):
        cx = tx + s * 0.48
        for (dx, dy) in ((-0.15, -0.15), (0.15, -0.15), (-0.15, 0.15), (0.15, 0.15)):
            p.rod("Laden", (cx + dx, 0.05 + dy, z0), (cx + dx * 0.9, 0.05 + dy * 0.9, z0 + 0.45), 0.012, segments=4)
        p.cyl("Laden", z0 + 0.45, z0 + 0.48, 0.2, 0.2, 12, x=cx, y=0.05)
        back = [(cx + s * 0.18, 0.05 + 0.16 * math.cos(a), z0 + 0.48 + 0.42 * math.sin(a)) for a in
                [math.pi * k / 8 for k in range(9)]]
        p.tube("Laden", back, [0.012] * 9, sides=4, tip=False)
    # Hängelampen am First
    count = 3 if w > 4 else 1
    rx = max(0.0, hw - hd)
    for i in range(count):
        x = 0.0 if count == 1 else -rx + 2 * rx * i / (count - 1)
        p.rod("Laden", (x, 0, zr), (x, 0, h - 0.15), 0.006, segments=4)
        p.lathe("Laden", [(0.0, h - 0.1), (0.05, h - 0.12), (0.17, h - 0.28), (0.18, h - 0.3), (0.0, h - 0.3)],
                segments=12, x=x)
        p.ball("Leuchte", x, 0, h - 0.33, 0.08, subdiv=2)
    return p.build(bevel=0.003)


def make_greenhouse(name):
    """Kleines Gewächshaus: Aluminiumrahmen, Satteldach aus Glas, Schiebetür, Pflanztisch mit Töpfen."""
    rnd = random.Random(5)
    p = Piece(name)
    w, d, h = 2.5, 1.9, 1.55
    hw, hd = w / 2, d / 2
    p.box("Stein", -hw, -hd, 0.0, hw, hd, 0.12)
    g = 0.01
    for (x0, y0, x1, y1) in ((-hw, -hd - g, hw, -hd + g), (-hw, hd - g, hw, hd + g),
                             (-hw - g, -hd, -hw + g, hd), (hw - g, -hd, hw + g, hd)):
        p.box("Glas", x0, y0, 0.12, x1, y1, h)
    ridge = h + 0.75
    for s in (-1, 1):
        p.polygon("Glas", [(-hw, s * hd, h), (hw, s * hd, h), (hw, 0, ridge), (-hw, 0, ridge)], up_hint=UP)
        p.polygon("Glas", [(s * hw, -hd, h), (s * hw, hd, h), (s * hw, 0, ridge)])
    n = 4
    for i in range(n + 1):
        x = -hw + w * i / n
        for s in (-1, 1):
            p.box("Metall", x - 0.02, s * hd - 0.02, 0.12, x + 0.02, s * hd + 0.02, h)
            p.rod("Metall", (x, s * hd, h), (x, 0, ridge), 0.02, segments=4, smooth=False)
    for y in (-hd / 2, 0.0, hd / 2):
        for s in (-1, 1):
            p.box("Metall", s * hw - 0.02, y - 0.02, 0.12, s * hw + 0.02, y + 0.02, h + (0.75 * (1 - abs(y) / hd) if y == 0 else 0.37))
    for s in (-1, 1):
        p.rod("Metall", (-hw, s * hd, h), (hw, s * hd, h), 0.025, segments=4)
        p.rod("Metall", (-hw, s * hd, 0.7), (hw, s * hd, 0.7), 0.015, segments=4)
    p.rod("Metall", (-hw, 0, ridge), (hw, 0, ridge), 0.03, segments=6)
    # Dachfenster aufgeklappt
    p.box_m("Glas", _m(0.4, -0.25, ridge - 0.12, rx=math.radians(-15)), 0.55, 0.45, 0.02)
    p.box_m("Metall", _m(0.4, -0.25, ridge - 0.12, rx=math.radians(-15)), 0.58, 0.48, 0.008)
    # Schiebetür
    p.box("Metall", -0.35, -hd - 0.05, 0.12, 0.35, -hd - 0.02, 1.5)
    p.box("Glas", -0.3, -hd - 0.06, 0.18, 0.3, -hd - 0.05, 1.45)
    # Pflanztisch mit Töpfen und Setzlingen
    p.box("Fachwerk", -hw + 0.1, hd - 0.55, 0.7, hw - 0.1, hd - 0.1, 0.74)
    for x in (-hw + 0.15, hw - 0.15):
        for y in (hd - 0.5, hd - 0.15):
            p.box("Fachwerk", x - 0.025, y - 0.025, 0.12, x + 0.025, y + 0.025, 0.7)
    for i in range(8):
        x = -hw + 0.3 + i * (w - 0.6) / 7
        y = hd - 0.32 + (0.08 if i % 2 else -0.08)
        p.lathe("Kasten", [(0.0, 0.74), (0.05, 0.74), (0.07, 0.86), (0.0, 0.86)], segments=8, x=x, y=y)
        for k in range(3):
            a = rnd.uniform(0, 6.28)
            p.ball("Laub2", x + math.cos(a) * 0.03, y + math.sin(a) * 0.03, 0.92 + rnd.uniform(0, 0.06), 0.045, subdiv=1)
    return p.build(bevel=0.002)


# ===========================================================================
# Spielplatz
# ===========================================================================
def make_swing(name):
    """Doppelschaukel aus Rundholz: A-Böcke, Querbalken, Ketten, Gummisitze. Breite 3.4 m."""
    p = Piece(name)
    h = 2.35
    hw = 1.7
    for x in (-hw, hw):
        for s in (-1, 1):
            p.rod("Fachwerk", (x + s * 0.02 * 0, s * 0.85, 0.0), (x, s * 0.05, h), 0.065, segments=8)
        beam(p, "Fachwerk", (x, -0.55, 0.75), (x, 0.55, 0.75), 0.06)
        for s in (-1, 1):
            p.box("Metall", x - 0.06, s * 0.85 - 0.08, 0.0, x + 0.06, s * 0.85 + 0.08, 0.02)
    p.rod("Fachwerk", (-hw - 0.2, 0, h + 0.03), (hw + 0.2, 0, h + 0.03), 0.08, segments=10)
    for x in (-hw, hw):  # Kopfbänder
        for s in (-1, 1):
            beam(p, "Fachwerk", (x, 0, h - 0.4), (x + 0.0, s * 0.3, h - 0.05), 0.04)
    for sx in (-0.75, 0.75):
        for dx in (-0.22, 0.22):
            p.cyl("Metall", h - 0.08, h - 0.02, 0.03, 0.03, 6, x=sx + dx)
            chain(p, (sx + dx, 0, h - 0.08), (sx + dx * 0.95, 0, 0.5), links=14)
        p.box("Akzent", sx - 0.24, -0.08, 0.44, sx + 0.24, 0.08, 0.5)
        p.box("Metall", sx - 0.25, -0.02, 0.48, sx + 0.25, 0.02, 0.52)
    return p.build(bevel=0.004)


def make_climb_tower(name, seed):
    """Spielturm: vier Rundpfosten, Plankenboden, Geländer mit Sprossen, Schindel-Satteldach,
    Leiter (-X), Kletterwand mit Griffen (+Y), Wellenrutsche (+X) bis etwa x = 3.3."""
    rnd = random.Random(seed)
    p = Piece(name)
    hs = 0.65
    zf = 1.25
    zt = 2.45
    for x in (-hs, hs):
        for y in (-hs, hs):
            p.cyl("Fachwerk", 0.0, zt, 0.065, 0.065, 10, x=x, y=y)
            p.ball("Fachwerk", x, y, zt, 0.07, subdiv=1)
    # Plankenboden
    for i in range(9):
        x0 = -hs + i * (2 * hs) / 9
        p.box("Fachwerk", x0 + 0.01, -hs - 0.04, zf - 0.05, x0 + 2 * hs / 9 - 0.01, hs + 0.04, zf)
    for y in (-hs, hs):
        beam(p, "Fachwerk", (-hs - 0.06, y, zf - 0.12), (hs + 0.06, y, zf - 0.12), 0.06, 0.12)
    # Geländer vorne (-Y) und hinten
    for y in (-hs, hs):
        p.rod("Fachwerk", (-hs, y, zf + 0.75), (hs, y, zf + 0.75), 0.035, segments=6)
        for i in range(1, 9):
            x = -hs + i * 2 * hs / 9
            p.rod("Fachwerk", (x, y, zf), (x, y, zf + 0.75), 0.018, segments=5)
    # Dach mit Schindeln (First entlang X)
    ov = 0.25
    rh = 0.75
    for s in (-1, 1):
        shingles(p, "Dach", -hs - ov, hs + ov, s * (hs + ov), zt + 0.05, 0.0, zt + 0.05 + rh, 7)
        p.polygon("Wand", [(s * (hs + 0.02), -hs - 0.02, zt), (s * (hs + 0.02), hs + 0.02, zt),
                           (s * (hs + 0.02), 0.0, zt + rh)])
        beam(p, "Fachwerk", (s * (hs + ov), -hs - ov, zt + 0.05), (s * (hs + ov), 0.0, zt + 0.05 + rh), 0.04, 0.12)
        beam(p, "Fachwerk", (s * (hs + ov), hs + ov, zt + 0.05), (s * (hs + ov), 0.0, zt + 0.05 + rh), 0.04, 0.12)
    p.rod("Fachwerk", (-hs - ov, 0, zt + 0.1 + rh), (hs + ov, 0, zt + 0.1 + rh), 0.05, segments=6)
    p.cyl("Metall", zt + rh + 0.1, zt + rh + 0.9, 0.012, 0.012, 6, x=hs)
    p.sheet("Akzent", [[(hs, 0, zt + rh + 0.88), (hs, 0, zt + rh + 0.6)],
                       [(hs + 0.45, 0.04, zt + rh + 0.8), (hs + 0.45, 0.04, zt + rh + 0.66)]],
            up_hint=Vector((0, -1, 0)))
    # Leiter an -X
    for y in (-0.25, 0.25):
        p.rod("Fachwerk", (-hs - 0.55, y, 0.0), (-hs, y, zf + 0.05), 0.03, segments=6)
    for k in range(5):
        t = (k + 0.6) / 5.6
        p.rod("Fachwerk", (-hs - 0.55 * (1 - t), -0.27, zf * t), (-hs - 0.55 * (1 - t), 0.27, zf * t), 0.025, segments=6)
    # Kletterwand an +Y mit bunten Griffen
    m = _m(0, hs + 0.45, zf / 2, rx=math.radians(-20))
    p.box_m("Laden", m, 1.2, 0.05, zf * 1.08)
    for k in range(10):
        u = rnd.uniform(-0.5, 0.5)
        v = rnd.uniform(-0.5, 0.5) * zf
        q = m @ Vector((u, 0.04, v))
        p.ball("Akzent" if k % 2 else "Bluete", q.x, q.y, q.z, rnd.uniform(0.04, 0.06), subdiv=1, sy=0.6)
    # Wellenrutsche nach +X
    rows = []
    n = 18
    x0, x1 = hs, hs + 2.7
    for i in range(n + 1):
        t = i / n
        x = x0 + (x1 - x0) * t
        z = zf * (1 - (3 * t * t - 2 * t * t * t)) + 0.3 * t * t + 0.06 * math.sin(t * math.pi * 3) * (1 - t)
        z = max(0.32, z) if t > 0.85 else z
        rows.append([(x, -0.33, z + 0.24), (x, -0.27, z + 0.02), (x, -0.2, z), (x, 0.2, z), (x, 0.27, z + 0.02),
                     (x, 0.33, z + 0.24)])
    p.sheet("Akzent", rows, up_hint=UP)
    for rr in (rows[0], rows[-1]):
        x, z = rr[2][0], rr[2][2]
        p.rod("Metall", (x, -0.2, z - 0.02), (x, 0.2, z - 0.02), 0.025, segments=6)
    for s in (-1, 1):
        p.rod("Metall", (x1 - 0.1, s * 0.2, 0.0), (x1 - 0.1, s * 0.2, rows[-2][2][2]), 0.03, segments=6)
        p.rod("Metall", (x0 + 0.9, s * 0.2, 0.0), (x0 + 0.9, s * 0.2, rows[6][2][2] - 0.03), 0.03, segments=6)
    for s in (-1, 1):  # Haltegriffe am Rutschenstart
        p.tube("Metall", [(hs, s * 0.3, zf), (hs + 0.05, s * 0.32, zf + 0.6), (hs + 0.3, s * 0.32, zf + 0.62)],
               [0.02] * 3, sides=6, tip=False)
    return p.build(bevel=0.004)


def make_seesaw(name):
    p = Piece(name)
    p.box("Metall", -0.25, -0.2, 0.0, 0.25, 0.2, 0.04)
    for s in (-1, 1):
        beam(p, "Akzent", (0, s * 0.18, 0.04), (0, s * 0.12, 0.45), 0.08)
    p.rod("Metall", (0, -0.2, 0.47), (0, 0.2, 0.47), 0.04, segments=10)
    tilt = math.radians(9)
    m = _m(0, 0, 0.52, ry=tilt)
    p.box_m("Fachwerk", m, 3.2, 0.26, 0.06)
    for u in (-1.35, 1.35):
        q = m @ Vector((u, 0, 0.04))
        p.box_m("Akzent", _m(q.x, q.y, q.z + 0.02, ry=tilt), 0.36, 0.3, 0.04)
        h0 = m @ Vector((u + (0.3 if u < 0 else -0.3), 0, 0.03))
        p.rod("Metall", h0, (h0.x, h0.y, h0.z + 0.3), 0.02, segments=6)
        p.rod("Metall", (h0.x, -0.16, h0.z + 0.3), (h0.x, 0.16, h0.z + 0.3), 0.022, segments=6)
        g = m @ Vector((u, 0, -0.06))
        p.lathe("Metall", [(0.0, 0.0), (0.18, 0.0), (0.2, 0.05), (0.2, 0.14), (0.18, 0.18), (0.0, 0.18)],
                segments=12, x=g.x, y=0.0)
    return p.build(bevel=0.004)


def make_spring_rider(name):
    """Federwippe in Pferdeform."""
    p = Piece(name)
    p.cyl("Metall", 0.0, 0.03, 0.22, 0.22, 12)
    pts = []
    for i in range(41):
        t = i / 40
        a = t * 2 * math.pi * 5
        pts.append((math.cos(a) * 0.1, math.sin(a) * 0.1, 0.03 + t * 0.32))
    p.tube("Metall", pts, [0.016] * len(pts), sides=5, tip=False)
    p.cyl("Metall", 0.35, 0.4, 0.13, 0.13, 10)
    p.ball("Akzent", 0, 0, 0.55, 0.22, subdiv=2, sx=1.7, sy=0.85, sz=0.8)
    p.tube("Akzent", [(0.28, 0, 0.6), (0.36, 0, 0.78), (0.42, 0, 0.92)], [0.09, 0.08, 0.07], sides=8, tip=False)
    p.ball("Akzent", 0.48, 0, 0.94, 0.11, subdiv=2, sx=1.5, sy=0.9)
    p.ball("Metall", 0.55, -0.07, 0.97, 0.018, subdiv=1)
    p.ball("Metall", 0.55, 0.07, 0.97, 0.018, subdiv=1)
    for s in (-1, 1):
        p.rod("Akzent", (0.42, s * 0.05, 1.02), (0.4, s * 0.06, 1.12), 0.025, 0.005, segments=5)
    p.rod("Metall", (0.38, -0.16, 0.86), (0.38, 0.16, 0.86), 0.015, segments=6)
    p.tube("Markise", [(0.36, 0, 1.02), (0.3, 0, 0.98), (0.26, 0, 0.88)], [0.04, 0.035, 0.03], sides=6, tip=False)
    p.tube("Markise", [(-0.35, 0, 0.6), (-0.45, 0, 0.5), (-0.5, 0, 0.35)], [0.05, 0.04, 0.02], sides=6)
    p.ball("Laden", -0.02, 0, 0.72, 0.13, subdiv=2, sx=1.3, sz=0.35)
    for s in (-1, 1):
        p.rod("Metall", (0.05, s * 0.17, 0.45), (0.05, s * 0.28, 0.45), 0.018, segments=6)
    return p.build(bevel=0.003)


def make_sandbox(name):
    """Sandkasten 2.2 x 2.2: Rundholzrahmen, Eck-Sitzbretter, Eimer und Schaufel."""
    p = Piece(name)
    hs = 1.1
    for k in range(2):
        z = 0.07 + k * 0.13
        for s in (-1, 1):
            p.rod("Fachwerk", (-hs - 0.05, s * hs, z), (hs + 0.05, s * hs, z), 0.07, segments=8)
            p.rod("Fachwerk", (s * hs, -hs - 0.05, z), (s * hs, hs + 0.05, z), 0.07, segments=8)
    p.box("Sockel", -hs + 0.05, -hs + 0.05, 0.0, hs - 0.05, hs - 0.05, 0.18)
    for (sx, sy) in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        p.prism("Fachwerk", [(sx * hs, sy * hs), (sx * (hs - 0.55), sy * hs), (sx * hs, sy * (hs - 0.55))], "z", 0.27, 0.31)
    # Eimer und Schaufel
    p.lathe("Akzent", [(0.0, 0.18), (0.09, 0.18), (0.12, 0.36), (0.0, 0.36)], segments=12, x=0.3, y=-0.2)
    p.tube("Metall", [(0.19, -0.2, 0.34), (0.3, -0.2, 0.46), (0.41, -0.2, 0.34)], [0.006] * 3, sides=4, tip=False)
    p.rod("Laden", (-0.2, 0.3, 0.2), (-0.55, 0.45, 0.3), 0.015, segments=5)
    p.box_m("Laden", _m(-0.15, 0.28, 0.19, rz=math.radians(-23)), 0.16, 0.12, 0.02)
    return p.build(bevel=0.004)


# ===========================================================================
# Eisbahn und Markt
# ===========================================================================
def make_stall(name, seed):
    """Holzbude (Glühwein, Markt): Bretterwände, Eckpfosten, Theke mit hochgeklapptem Laden,
    Schindel-Satteldach, Schild, Tannengirlande mit Lichtern, Regal mit Tassen, Topf, Laterne.
    Öffnung nach -Y. Breite 2.6 m, Tiefe 1.8 m."""
    rnd = random.Random(seed)
    p = Piece(name)
    hw, hd = 1.3, 0.9
    h = 2.15
    p.box("Fachwerk", -hw - 0.05, -hd - 0.05, 0.0, hw + 0.05, hd + 0.05, 0.15)
    for x in (-hw, hw):
        for y in (-hd, hd):
            p.box("Stamm", x - 0.06, y - 0.06, 0.15, x + 0.06, y + 0.06, h)
    def boards(axis, fixed, c0, c1, z0, z1, width=0.15):
        n = max(1, int((c1 - c0) / width))
        for i in range(n):
            a = c0 + (c1 - c0) * i / n + 0.004
            b = c0 + (c1 - c0) * (i + 1) / n - 0.004
            depth = 0.03 + 0.008 * (i % 3)
            if axis == "x":
                p.box("Wand", a, fixed - depth, z0, b, fixed + depth, z1)
            else:
                p.box("Wand", fixed - depth, a, z0, fixed + depth, b, z1)
    boards("x", hd, -hw, hw, 0.15, h)
    boards("y", -hw, -hd, hd, 0.15, h)
    boards("y", hw, -hd, hd, 0.15, h)
    boards("x", -hd, -hw, hw, 0.15, 1.0)
    p.box("Wand", -hw, -hd - 0.04, 1.85, hw, -hd + 0.04, h)
    # Theke
    p.box("Fachwerk", -hw - 0.05, -hd - 0.28, 1.0, hw + 0.05, -hd + 0.2, 1.06)
    for x in (-hw + 0.3, 0.0, hw - 0.3):
        beam(p, "Stamm", (x, -hd - 0.02, 0.7), (x, -hd - 0.24, 0.99), 0.04)
    # hochgeklappter Laden mit Stützen
    m = _m(0, -hd - 0.38, 1.92, rx=math.radians(-70))
    p.box_m("Laden", m, 2 * hw, 0.04, 0.85)
    for x in (-hw + 0.1, hw - 0.1):
        p.rod("Stamm", (x, -hd - 0.02, 1.5), (x, -hd - 0.72, 1.86), 0.015, segments=4)
    # Satteldach mit Schindeln (First entlang X)
    ov = 0.35
    rh = 0.7
    for s in (-1, 1):
        shingles(p, "Dach", -hw - ov, hw + ov, s * (hd + ov), h + 0.02, 0.0, h + 0.02 + rh, 6)
        p.polygon("Wand", [(s * (hw + 0.02), -hd - 0.02, h), (s * (hw + 0.02), hd + 0.02, h), (s * (hw + 0.02), 0.0, h + rh)])
        for y0 in (-1, 1):
            beam(p, "Stamm", (s * (hw + ov), y0 * (hd + ov), h + 0.02), (s * (hw + ov), 0.0, h + 0.02 + rh), 0.04, 0.14)
    p.rod("Stamm", (-hw - ov, 0, h + 0.07 + rh), (hw + ov, 0, h + 0.07 + rh), 0.05, segments=6)
    # Schild über der Theke
    p.box("Stamm", -0.75, -hd - 0.12, 1.9, 0.75, -hd - 0.06, 2.3)
    p.box("Schild", -0.68, -hd - 0.14, 1.95, 0.68, -hd - 0.11, 2.25)
    # Tannengirlande mit Lichtern an der vorderen Traufe
    a, b = Vector((-hw - ov, -hd - ov - 0.04, h - 0.05)), Vector((hw + ov, -hd - ov - 0.04, h - 0.05))
    pts = sag(a, b, 24, 0.18)
    for i, q in enumerate(pts):
        p.ball("Laub" if i % 2 else "Laub2", q.x, q.y, q.z, 0.075, subdiv=1, sz=0.8)
        if i % 3 == 1:
            p.ball("Leuchte", q.x, q.y - 0.06, q.z - 0.05, 0.03, subdiv=1)
    for x in (-hw - ov, hw + ov):
        for k in range(5):
            p.ball("Laub2", x, -hd - ov - 0.04, h - 0.1 - k * 0.12, 0.07, subdiv=1)
    # Innen: Regal mit Tassen, Topf auf der Theke
    p.box("Fachwerk", -hw + 0.1, hd - 0.3, 1.4, hw - 0.1, hd - 0.04, 1.43)
    for i in range(12):
        x = -hw + 0.2 + i * 0.2
        p.lathe("Akzent" if i % 2 else "Rahmen", [(0.0, 1.43), (0.04, 1.43), (0.045, 1.53), (0.0, 1.53)],
                segments=8, x=x, y=hd - 0.16)
    p.lathe("Metall", [(0.0, 1.06), (0.2, 1.06), (0.22, 1.1), (0.22, 1.32), (0.24, 1.34), (0.0, 1.34)],
            segments=14, x=-0.5, y=-hd + 0.02)
    p.rod("Metall", (-0.5, -hd + 0.02, 1.34), (-0.35, -hd - 0.1, 1.55), 0.01, segments=4)
    for i in range(5):
        p.lathe("Akzent", [(0.0, 1.06), (0.04, 1.06), (0.045, 1.16), (0.0, 1.16)], segments=8,
                x=0.2 + i * 0.13, y=-hd - 0.15)
    # Laterne an der Ecke
    lx, ly = hw + 0.18, -hd - 0.18
    p.rod("Metall", (hw, -hd, 1.85), (lx, ly, 1.85), 0.012, segments=4)
    p.rod("Metall", (lx, ly, 1.85), (lx, ly, 1.75), 0.006, segments=4)
    p.cyl("Metall", 1.72, 1.75, 0.07, 0.04, 6)
    p.box("Leuchte", lx - 0.05, ly - 0.05, 1.5, lx + 0.05, ly + 0.05, 1.72)
    for (dx, dy) in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        p.rod("Metall", (lx + dx * 0.055, ly + dy * 0.055, 1.5), (lx + dx * 0.055, ly + dy * 0.055, 1.72), 0.006, segments=4)
    p.cyl("Metall", 1.46, 1.5, 0.07, 0.07, 6, x=lx, y=ly)
    return p.build(bevel=0.003)


def make_snowman(name):
    p = Piece(name)
    p.ball("Schnee", 0, 0, 0.42, 0.45, subdiv=3, sz=0.9)
    p.ball("Schnee", 0, 0, 1.02, 0.32, subdiv=3, sz=0.95)
    p.ball("Schnee", 0, 0, 1.47, 0.22, subdiv=3)
    for s in (-1, 1):
        p.ball("Metall", s * 0.08, -0.19, 1.53, 0.025, subdiv=1)
    for k in range(5):
        a = math.radians(-60 + k * 30)
        p.ball("Metall", math.sin(a) * 0.12, -0.19 + abs(math.sin(a)) * 0.04, 1.4 - math.cos(a) * 0.04 + 0.02, 0.015, subdiv=1)
    p.rod("Kasten", (0, -0.2, 1.47), (0, -0.42, 1.45), 0.035, 0.004, segments=8)
    for z in (0.92, 1.05, 1.18):
        p.ball("Metall", 0, -0.31, z, 0.025, subdiv=1)
    for s in (-1, 1):
        arm = [(s * 0.25, 0, 1.12), (s * 0.45, 0.02, 1.25), (s * 0.62, 0.0, 1.38)]
        p.tube("Stamm", arm, [0.022, 0.018, 0.01], sides=5)
        p.tube("Stamm", [(s * 0.5, 0.01, 1.29), (s * 0.58, -0.04, 1.42)], [0.01, 0.006], sides=4)
        p.tube("Stamm", [(s * 0.55, 0.01, 1.34), (s * 0.68, 0.03, 1.32)], [0.008, 0.005], sides=4)
    p.lathe("Metall", [(0.0, 1.62), (0.27, 1.62), (0.27, 1.645), (0.16, 1.65), (0.15, 1.92), (0.0, 1.93)], segments=16)
    p.cyl("Akzent", 1.655, 1.71, 0.162, 0.158, 16)
    ring = [(0.24 * math.cos(a), 0.24 * math.sin(a), 1.29) for a in [2 * math.pi * k / 16 for k in range(17)]]
    p.tube("Markise", ring, [0.05] * 17, sides=6, tip=False)
    p.tube("Markise", [(0.12, -0.22, 1.27), (0.16, -0.27, 1.12), (0.15, -0.3, 0.98)], [0.045, 0.04, 0.035], sides=6, tip=False)
    for k in range(4):
        p.rod("Markise2", (0.15 - 0.03 + k * 0.02, -0.3, 0.98), (0.15 - 0.03 + k * 0.02, -0.31, 0.92), 0.006, segments=3)
    return p.build()


def make_pole(name):
    """Holzpfahl für Lichterketten (3.2 m)."""
    p = Piece(name)
    p.cyl("Stamm", 0.0, 3.2, 0.065, 0.055, 8)
    p.cyl("Metall", 3.2, 3.24, 0.07, 0.07, 8)
    p.tube("Metall", [(0, 0, 3.05), (0.12, 0, 3.08), (0.15, 0, 3.0)], [0.008] * 3, sides=4, tip=False)
    return p.build(bevel=0.004)


def make_star(name):
    """Stern für die Tannenspitze."""
    p = Piece(name)
    pts = []
    for k in range(10):
        a = math.pi / 2 + k * math.pi / 5
        r = 0.42 if k % 2 == 0 else 0.17
        pts.append((math.cos(a) * r, math.sin(a) * r))
    p.prism("Leuchte", [(x, z + 0.5) for (x, z) in pts], "y", -0.05, 0.05)
    p.ball("Leuchte", 0, 0, 0.5, 0.12, subdiv=2, sy=0.6)
    p.rod("Metall", (0, 0, 0.0), (0, 0, 0.12), 0.02, segments=5)
    return p.build()


def make_baubles(name, seed):
    """Weihnachtskugeln und Holzschmuck für den großen Baum (Kegel bis 6 m)."""
    rnd = random.Random(seed)
    p = Piece(name)
    for k in range(70):
        z = rnd.uniform(0.9, 5.2)
        r = (1.0 - (z - 0.5) / 6.2) * 2.15 * 0.95
        a = rnd.uniform(0, 2 * math.pi)
        x, y = math.cos(a) * r, math.sin(a) * r
        roles = ("Akzent", "Bluete", "Rahmen", "Laden", "Markise")
        p.ball(roles[k % 5], x, y, z, rnd.uniform(0.06, 0.1), subdiv=2)
        p.cyl("Metall", z + 0.07, z + 0.1, 0.015, 0.015, 5, x=x, y=y)
    return p.build()


# ===========================================================================
# Schneespaß
# ===========================================================================
def make_sled(name):
    p = Piece(name)
    for s in (-1, 1):
        x = s * 0.2
        pts = [(x, 0.55, 0.02), (x, -0.4, 0.02), (x, -0.55, 0.06), (x, -0.62, 0.16), (x, -0.56, 0.26), (x, -0.48, 0.25)]
        p.tube("Metall", pts, [0.012] * len(pts), sides=5, tip=False)
        for y in (-0.35, 0.0, 0.4):
            p.box("Fachwerk", x - 0.02, y - 0.03, 0.02, x + 0.02, y + 0.03, 0.2)
        p.box("Fachwerk", x - 0.025, -0.5, 0.17, x + 0.025, 0.6, 0.21)
    for i in range(6):
        y = -0.42 + i * 0.18
        p.box("Fachwerk", -0.26, y, 0.21, 0.26, y + 0.12, 0.235)
    p.tube("Schild", [(-0.18, -0.52, 0.24), (-0.1, -0.8, 0.1), (0.1, -0.9, 0.03), (0.25, -0.75, 0.03)], [0.008] * 4,
           sides=4, tip=False)
    return p.build(bevel=0.003)


def make_igloo(name):
    """Iglu aus Schneeblöcken mit Eingangstunnel (nach -Y), innen ein warmes Licht."""
    p = Piece(name)
    R = 1.35
    rings = 7
    for k in range(rings):
        phi = math.radians(4 + k * 11.5)
        r = R * math.cos(phi)
        z = R * math.sin(phi)
        n = max(5, int(2 * math.pi * r / 0.42))
        off = 0.5 * (k % 2)
        for i in range(n):
            a = 2 * math.pi * (i + off) / n
            if k < 3 and abs(math.atan2(math.sin(a - (-math.pi / 2)), math.cos(a - (-math.pi / 2)))) < 0.36:
                continue  # Eingang
            m = (Matrix.Translation((math.cos(a) * r, math.sin(a) * r, z)) @ Matrix.Rotation(a, 4, "Z")
                 @ Matrix.Rotation(-phi, 4, "Y"))
            p.box_m("Schnee", m, 0.26, 2 * math.pi * r / n - 0.025, 0.21)
    p.ball("Schnee", 0, 0, R * math.sin(math.radians(4 + rings * 11.5)) - 0.05, 0.38, subdiv=2, sz=0.5)
    p.ball("Schnee", 0, 0, 0.0, R - 0.12, subdiv=3, sz=0.95)   # Innenschale
    for j in range(3):
        y = -R + 0.05 - j * 0.3
        for i in range(7):
            a = math.pi * i / 6
            m = Matrix.Translation((math.cos(a) * 0.45, y, math.sin(a) * 0.45)) @ Matrix.Rotation(-a + math.pi / 2, 4, "Y")
            p.box_m("Schnee", m, 0.18, 0.28, 0.22)
    p.ball("Leuchte", 0, -R + 0.25, 0.25, 0.1, subdiv=2)
    return p.build()


def make_snowfort(name):
    p = Piece(name)
    for row in range(3):
        n = 8 - row
        for i in range(n):
            x = -1.4 + (i + 0.5 * row) * 0.38
            z0 = row * 0.27
            p.box_m("Schnee", _m(x, 0, z0 + 0.13, rz=0.03 * ((i * 7) % 3 - 1)), 0.35, 0.35, 0.25)
    for i in range(4):
        x = -1.25 + i * 0.66
        p.box_m("Schnee", _m(x, 0, 0.94, rz=0.05), 0.3, 0.33, 0.22)
    for (x, y, z) in ((0.2, -0.5, 0.11), (0.42, -0.5, 0.11), (0.31, -0.5, 0.29), (0.31, -0.32, 0.11),
                      (0.6, -0.45, 0.11), (0.05, -0.38, 0.11)):
        p.ball("Schnee", x, y, z, 0.11, subdiv=2)
    p.rod("Stamm", (1.3, 0.05, 0.6), (1.3, 0.05, 1.9), 0.02, segments=5)
    p.sheet("Akzent", [[(1.3, 0.05, 1.88), (1.3, 0.05, 1.6)], [(1.75, 0.0, 1.82), (1.75, 0.0, 1.62)]],
            up_hint=Vector((0, -1, 0)))
    return p.build()


def make_hill(name):
    """Rodelhügel (Radius 1, Höhe 1 – wird im Spiel gestreckt)."""
    p = Piece(name)
    prof = []
    for i in range(13):
        t = i / 12
        r = 1.0 * (1 - t) + 0.001
        z = 1.0 * (0.5 - 0.5 * math.cos(math.pi * t))
        prof.append((r, z))
    prof.append((0.0, 1.0))
    p.lathe("Schnee", prof, segments=28)
    return p.build()


# ===========================================================================
# Gemüsegarten
# ===========================================================================
def cabbage(p, x, y, z, s, rnd):
    p.ball("Laub2", x, y, z + 0.1 * s, 0.11 * s, subdiv=2)
    for k in range(6):
        a = 2 * math.pi * k / 6 + rnd.uniform(-0.3, 0.3)
        m = (Matrix.Translation((x + math.cos(a) * 0.1 * s, y + math.sin(a) * 0.1 * s, z + 0.08 * s))
             @ Matrix.Rotation(a, 4, "Z") @ Matrix.Rotation(math.radians(-55), 4, "Y"))
        p.box_m("Laub", m, 0.16 * s, 0.13 * s, 0.015)


def make_raised_bed(name, seed):
    """Hochbeet 1.6 x 0.9 aus Brettern mit Eckpfosten, Erde, Kohlköpfen, Lauch und Pflanzschildern."""
    rnd = random.Random(seed)
    p = Piece(name)
    hw, hd = 0.8, 0.45
    for k in range(3):
        z0 = k * 0.16
        for s in (-1, 1):
            p.box("Fachwerk", -hw, s * hd - 0.025, z0 + 0.005, hw, s * hd + 0.025, z0 + 0.155)
            p.box("Fachwerk", s * hw - 0.025, -hd, z0 + 0.005, s * hw + 0.025, hd, z0 + 0.155)
    for sx in (-1, 1):
        for sy in (-1, 1):
            p.box("Stamm", sx * hw - 0.04, sy * hd - 0.04, 0.0, sx * hw + 0.04, sy * hd + 0.04, 0.52)
    p.box("Fachwerk", -hw - 0.05, -hd - 0.08, 0.48, hw + 0.05, -hd + 0.03, 0.5)
    p.box("Stamm", -hw + 0.03, -hd + 0.03, 0.0, hw - 0.03, hd - 0.03, 0.42)
    for i in range(4):
        cabbage(p, -0.55 + i * 0.37, -0.18, 0.42, 1.0 + rnd.uniform(-0.15, 0.15), rnd)
    for i in range(9):
        x = -0.65 + i * 0.16
        p.rod("Rahmen", (x, 0.18, 0.42), (x, 0.18, 0.62), 0.018, segments=5)
        for k in range(3):
            a = rnd.uniform(0, 6.28)
            p.tube("Laub", [(x, 0.18, 0.6), (x + math.cos(a) * 0.05, 0.18 + math.sin(a) * 0.05, 0.78),
                            (x + math.cos(a) * 0.12, 0.18 + math.sin(a) * 0.12, 0.85)], [0.012, 0.01, 0.004], sides=4)
    for x in (-0.72, 0.7):
        p.rod("Fachwerk", (x, -0.38, 0.42), (x, -0.38, 0.6), 0.008, segments=4)
        p.box("Rahmen", x - 0.05, -0.39, 0.56, x + 0.05, -0.37, 0.64)
    return p.build(bevel=0.003)


def make_shed(name):
    """Geräteschuppen: senkrechte Bretter mit Deckleisten, Tür mit Z-Strebe, Fenster, Pultdach mit Dachpappe,
    Regenrinne mit Fallrohr, Rechen und Schaufel an der Wand. Tür nach -Y."""
    p = Piece(name)
    hw, hd = 1.0, 0.75
    hf, hb = 2.15, 1.85
    p.box("Stein", -hw - 0.05, -hd - 0.05, 0.0, hw + 0.05, hd + 0.05, 0.1)
    def wall_z(y):
        return hf + (hb - hf) * (y + hd) / (2 * hd)
    n = int(2 * hw / 0.16)
    for s in (-1, 1):
        y = s * hd
        for i in range(n):
            x0 = -hw + i * 2 * hw / n
            p.box("Wand", x0 + 0.003, y - 0.025, 0.1, x0 + 2 * hw / n - 0.003, y + 0.025, wall_z(y))
            if i > 0:
                p.box("Wand", x0 - 0.02, y + s * 0.025, 0.1, x0 + 0.02, y + s * 0.045, wall_z(y) - 0.02)
    m = int(2 * hd / 0.16)
    for s in (-1, 1):
        x = s * hw
        for i in range(m):
            y0 = -hd + i * 2 * hd / m
            y1 = y0 + 2 * hd / m
            p.box("Wand", x - 0.025, y0 + 0.003, 0.1, x + 0.025, y1 - 0.003, wall_z(y1))
    # Tür mit Z-Strebe
    y = -hd - 0.03
    p.box("Tuer", -0.4, y - 0.02, 0.12, 0.4, y + 0.01, 1.85)
    for z in (0.35, 1.6):
        p.box("Fachwerk", -0.38, y - 0.05, z - 0.06, 0.38, y - 0.02, z + 0.06)
    beam(p, "Fachwerk", (-0.33, y - 0.035, 0.38), (0.33, y - 0.035, 1.57), 0.03, 0.1)
    for z in (0.35, 1.6):
        p.box("Metall", -0.42, y - 0.06, z - 0.03, -0.1, y - 0.05, z + 0.03)
    p.ball("Metall", 0.3, y - 0.07, 1.0, 0.025, subdiv=1)
    # Fenster an +X
    x = hw + 0.03
    p.box("Rahmen", x - 0.01, -0.35, 1.05, x + 0.03, 0.35, 1.6)
    p.box("Glas", x + 0.02, -0.3, 1.1, x + 0.035, 0.3, 1.55)
    p.box("Rahmen", x + 0.02, -0.02, 1.1, x + 0.04, 0.02, 1.55)
    p.box("Rahmen", x + 0.02, -0.3, 1.31, x + 0.04, 0.3, 1.34)
    p.box("Rahmen", x - 0.01, -0.4, 1.0, x + 0.08, 0.4, 1.05)
    # Pultdach mit Dachpappe-Bahnen
    ov = 0.2
    za, zb = hf + 0.06, hb + 0.06
    ya, yb = -hd - ov, hd + ov
    slope = (zb - za) / (yb - ya)
    for i in range(6):
        t0, t1 = i / 6, (i + 1) / 6
        y0, y1 = ya + (yb - ya) * t0, ya + (yb - ya) * t1
        p.box_m("Dach", Matrix.Translation((0, (y0 + y1) / 2, za + slope * ((y0 + y1) / 2 - ya) + 0.02 * (i % 2)))
                @ Matrix.Rotation(math.atan(slope), 4, "X"), 2 * hw + 2 * ov, (y1 - y0) + 0.04, 0.05)
    for s in (-1, 1):
        beam(p, "Fachwerk", (s * (hw + ov), ya, za - 0.04), (s * (hw + ov), yb, zb - 0.04), 0.03, 0.15)
    p.box("Fachwerk", -hw - ov, ya - 0.03, za - 0.12, hw + ov, ya, za + 0.03)
    # Regenrinne und Fallrohr (vorne)
    p.rod("Metall", (-hw - ov, ya - 0.08, za - 0.1), (hw + ov, ya - 0.08, za - 0.12), 0.05, segments=8)
    p.tube("Metall", [(hw + 0.1, ya - 0.08, za - 0.12), (hw + 0.1, ya + 0.05, za - 0.4), (hw + 0.1, -hd - 0.05, 0.9),
                      (hw + 0.1, -hd - 0.05, 0.55)], [0.03] * 4, sides=6, tip=False)
    # Rechen und Schaufel an der Seite (-X)
    x = -hw - 0.06
    p.rod("Fachwerk", (x, -0.3, 0.0), (x - 0.12, -0.35, 1.45), 0.015, segments=5)
    p.box("Metall", x - 0.15, -0.5, 1.4, x - 0.1, -0.2, 1.43)
    for k in range(8):
        yy = -0.5 + k * 0.04
        p.rod("Metall", (x - 0.13, yy, 1.4), (x - 0.13, yy, 1.32), 0.004, segments=3)
    p.rod("Fachwerk", (x, 0.25, 0.25), (x - 0.1, 0.3, 1.4), 0.015, segments=5)
    p.box_m("Metall", _m(x, 0.24, 0.15, ry=math.radians(5)), 0.03, 0.2, 0.28)
    return p.build(bevel=0.003)


def make_barrel(name):
    p = Piece(name)
    prof = [(0.0, 0.0), (0.26, 0.0)]
    for i in range(9):
        t = i / 8
        prof.append((0.26 + 0.05 * math.sin(math.pi * t), 0.02 + 0.86 * t))
    prof.append((0.0, 0.88))
    p.lathe("Fachwerk", prof, segments=20, smooth=False)
    for z in (0.12, 0.76):
        r = 0.26 + 0.05 * math.sin(math.pi * (z - 0.02) / 0.86) + 0.008
        p.cyl("Metall", z - 0.03, z + 0.03, r, r, 20)
    p.cyl("Eis", 0.84, 0.865, 0.27, 0.27, 20)
    p.cyl("Metall", 0.1, 0.16, 0.025, 0.025, 6, x=0.3)
    return p.build()


def make_scarecrow(name):
    p = Piece(name)
    p.cyl("Stamm", 0.0, 1.95, 0.04, 0.035, 6)
    beam(p, "Stamm", (-0.6, 0, 1.4), (0.6, 0, 1.4), 0.05)
    p.box_m("Markise", _m(0, 0, 1.15), 0.42, 0.24, 0.55)
    p.box_m("Markise", _m(0, -0.002, 0.82), 0.46, 0.26, 0.12)
    for s in (-1, 1):
        p.rod("Markise", (s * 0.2, 0, 1.38), (s * 0.58, 0, 1.36), 0.07, 0.06, segments=8)
        for k in range(5):
            a = math.radians(-50 + k * 25)
            p.rod("Kasten", (s * 0.6, 0, 1.36), (s * (0.6 + 0.12 * math.cos(a)), 0.03 * k - 0.06, 1.36 + 0.12 * math.sin(a)),
                  0.008, segments=3)
        for k in range(4):
            p.rod("Kasten", (s * 0.1, 0, 0.78), (s * (0.08 + 0.03 * k), -0.02, 0.62), 0.008, segments=3)
    for z in (1.3, 1.15, 1.0):
        p.ball("Metall", 0, -0.13, z, 0.018, subdiv=1)
    p.ball("Schild", 0, 0, 1.62, 0.15, subdiv=2, sz=1.1)
    p.ball("Metall", -0.05, -0.13, 1.66, 0.015, subdiv=1)
    p.ball("Metall", 0.05, -0.13, 1.66, 0.015, subdiv=1)
    p.lathe("Kasten", [(0.0, 1.74), (0.3, 1.73), (0.3, 1.75), (0.13, 1.76), (0.11, 1.92), (0.0, 1.93)], segments=14)
    p.cyl("Akzent", 1.765, 1.8, 0.128, 0.125, 14)
    return p.build()


# ===========================================================================
# Pavillon und Brunnen
# ===========================================================================
def make_gazebo(name):
    """Achteckiger Pavillon: Stufensockel, Säulen mit Basis und Kapitell, Geländer mit Docken,
    Fries mit Zierbögen, geschwungenes Dach (Rolle Dach) mit Graten, Laterne als Bekrönung,
    innen eine Hängelaterne. Eingang nach -Y. Radius 1.9 m."""
    p = Piece(name)
    R = 1.75
    rot = math.pi / 8
    p.lathe("Stein", [(0.0, 0.0), (R + 0.35, 0.0), (R + 0.35, 0.15), (R + 0.18, 0.15), (R + 0.18, 0.3), (0.0, 0.3)],
            segments=8, rot=rot, smooth=False)
    p.cyl("Rahmen", 0.3, 0.32, R + 0.12, R + 0.12, 8, rot=rot)
    zt = 2.55
    cols = []
    for k in range(8):
        a = rot + k * math.pi / 4
        x, y = math.cos(a) * R, math.sin(a) * R
        cols.append((x, y))
        p.lathe("Rahmen", [(0.0, 0.32), (0.11, 0.32), (0.11, 0.4), (0.085, 0.44), (0.075, 0.5), (0.065, zt - 0.2),
                           (0.08, zt - 0.15), (0.1, zt - 0.08), (0.12, zt - 0.06), (0.12, zt), (0.0, zt)],
                segments=10, x=x, y=y)
    entrance = 6  # Feld zwischen den Säulen, das nach -Y zeigt
    for k in range(8):
        a0, a1 = cols[k], cols[(k + 1) % 8]
        mid_a = rot + (k + 0.5) * math.pi / 4
        is_entrance = abs(math.atan2(math.sin(mid_a + math.pi / 2), math.cos(mid_a + math.pi / 2))) < 0.3
        if not is_entrance:
            p.rod("Rahmen", (a0[0], a0[1], 1.25), (a1[0], a1[1], 1.25), 0.04, segments=6)
            p.rod("Rahmen", (a0[0], a0[1], 0.45), (a1[0], a1[1], 0.45), 0.03, segments=6)
            for i in range(1, 8):
                t = i / 8
                x = a0[0] + (a1[0] - a0[0]) * t
                y = a0[1] + (a1[1] - a0[1]) * t
                p.lathe("Rahmen", [(0.0, 0.45), (0.03, 0.45), (0.045, 0.62), (0.03, 0.85), (0.04, 1.0),
                                   (0.025, 1.22), (0.0, 1.22)], segments=6, x=x, y=y)
        # Zierbogen zwischen den Säulen oben
        pts = []
        for i in range(9):
            t = i / 8
            x = a0[0] + (a1[0] - a0[0]) * t
            y = a0[1] + (a1[1] - a0[1]) * t
            pts.append((x, y, zt - 0.45 + 0.3 * math.sin(math.pi * t)))
        p.tube("Rahmen", pts, [0.025] * 9, sides=4, tip=False)
        for i in range(1, 4):
            t = i / 4
            x = a0[0] + (a1[0] - a0[0]) * t
            y = a0[1] + (a1[1] - a0[1]) * t
            p.rod("Rahmen", (x, y, zt - 0.45 + 0.3 * math.sin(math.pi * t)), (x, y, zt), 0.012, segments=4)
    p.lathe("Rahmen", [(R - 0.08, zt), (R + 0.2, zt), (R + 0.2, zt + 0.2), (R + 0.28, zt + 0.25), (R - 0.08, zt + 0.25)],
            segments=8, rot=rot, smooth=False)
    # geschwungenes Dach (Glockenform)
    prof = [(R + 0.45, zt + 0.2)]
    for i in range(1, 10):
        t = i / 9
        r = (R + 0.45) * (1 - t) + 0.18 * t
        z = zt + 0.2 + 1.6 * (t ** 0.75) + 0.12 * math.sin(math.pi * t)
        prof.append((r, z))
    prof.append((0.0, prof[-1][1]))
    p.lathe("Dach", prof, segments=8, rot=rot, smooth=False)
    p.lathe("Dach", [(0.0, zt + 0.15), (R + 0.45, zt + 0.15), (R + 0.45, zt + 0.2), (0.0, zt + 0.2)], segments=8, rot=rot)
    for k in range(8):  # Grate
        a = rot + k * math.pi / 4
        pts = [(math.cos(a) * r * 1.0 / math.cos(math.pi / 8), math.sin(a) * r * 1.0 / math.cos(math.pi / 8), z + 0.03)
               for (r, z) in prof[:-1]]
        p.tube("Rahmen", pts, [0.03] * len(pts), sides=4, tip=False)
    ztop = prof[-1][1]
    # kleine Laterne als Bekrönung
    p.cyl("Rahmen", ztop, ztop + 0.06, 0.2, 0.2, 8, rot=rot)
    for k in range(8):
        a = rot + k * math.pi / 4
        p.rod("Rahmen", (math.cos(a) * 0.16, math.sin(a) * 0.16, ztop + 0.06), (math.cos(a) * 0.16, math.sin(a) * 0.16,
              ztop + 0.36), 0.015, segments=4)
    p.cyl("Glas", ztop + 0.06, ztop + 0.36, 0.14, 0.14, 8, rot=rot)
    p.lathe("Dach", [(0.24, ztop + 0.36), (0.12, ztop + 0.52), (0.04, ztop + 0.6), (0.0, ztop + 0.62)], segments=8, rot=rot)
    p.lathe("Metall", [(0.0, ztop + 0.6), (0.04, ztop + 0.64), (0.025, ztop + 0.7), (0.05, ztop + 0.76),
                       (0.0, ztop + 0.8), (0.008, ztop + 0.8), (0.004, ztop + 1.05), (0.0, ztop + 1.06)], segments=8)
    # Hängelaterne innen
    p.rod("Metall", (0, 0, zt + 0.2), (0, 0, zt - 0.4), 0.008, segments=4)
    p.cyl("Metall", zt - 0.44, zt - 0.4, 0.12, 0.06, 6)
    p.cyl("Leuchte", zt - 0.72, zt - 0.44, 0.08, 0.1, 6)
    p.cyl("Metall", zt - 0.76, zt - 0.72, 0.08, 0.08, 6)
    # Bank im Inneren (halbrund hinten)
    for k in range(3):
        a = math.pi / 2 + (k - 1) * math.pi / 4
        x, y = math.cos(a) * (R - 0.35), math.sin(a) * (R - 0.35)
        p.box_m("Fachwerk", _m(x, y, 0.72, rz=a + math.pi / 2), 1.2, 0.36, 0.05)
        for s in (-1, 1):
            q = _m(x, y, 0.5, rz=a + math.pi / 2) @ Vector((s * 0.5, 0, 0))
            p.box("Metall", q.x - 0.03, q.y - 0.03, 0.32, q.x + 0.03, q.y + 0.03, 0.7)
    return p.build(bevel=0.004)


def make_fountain(name):
    """Brunnen aus Stein mit Becken, Schale auf Säule und kleiner Oberschale, zugefroren mit Eiszapfen."""
    p = Piece(name)
    R = 1.35
    p.lathe("Stein", [(0.0, 0.0), (R + 0.05, 0.0), (R + 0.05, 0.08), (R, 0.1), (R, 0.42), (R + 0.08, 0.46),
                      (R + 0.08, 0.55), (R - 0.12, 0.55), (R - 0.12, 0.42), (0.0, 0.42)], segments=32, smooth=False)
    p.cyl("Eis", 0.4, 0.47, R - 0.12, R - 0.12, 32)
    p.lathe("Stein", [(0.0, 0.42), (0.22, 0.42), (0.22, 0.5), (0.16, 0.56), (0.13, 0.8), (0.16, 0.98), (0.0, 1.0)],
            segments=16)
    bowl = [(0.0, 0.98), (0.14, 0.98), (0.35, 1.08), (0.62, 1.2), (0.66, 1.26), (0.6, 1.27), (0.0, 1.2)]
    p.lathe("Stein", bowl, segments=24)
    p.cyl("Eis", 1.2, 1.24, 0.58, 0.58, 24)
    p.lathe("Stein", [(0.0, 1.22), (0.08, 1.22), (0.06, 1.5), (0.09, 1.56), (0.0, 1.58)], segments=12)
    p.lathe("Stein", [(0.0, 1.56), (0.08, 1.56), (0.24, 1.64), (0.3, 1.7), (0.0, 1.7)], segments=16)
    p.cyl("Eis", 1.68, 1.71, 0.27, 0.27, 16)
    p.lathe("Stein", [(0.0, 1.7), (0.05, 1.72), (0.07, 1.8), (0.045, 1.9), (0.0, 1.98)], segments=10)
    for (r, z, n, length) in ((0.66, 1.24, 18, 0.32), (0.3, 1.68, 10, 0.2), (R + 0.08, 0.5, 30, 0.14)):
        rnd = random.Random(int(r * 100))
        for k in range(n):
            a = 2 * math.pi * k / n + rnd.uniform(-0.1, 0.1)
            l = length * rnd.uniform(0.4, 1.0)
            p.cyl("Eis", z - l, z, 0.0, 0.025 + l * 0.08, 5, x=math.cos(a) * r, y=math.sin(a) * r)
    # gefrorene Wasserfäden von der Schale
    for k in range(8):
        a = 2 * math.pi * k / 8
        p.tube("Eis", [(math.cos(a) * 0.64, math.sin(a) * 0.64, 1.24), (math.cos(a) * 0.72, math.sin(a) * 0.72, 0.9),
                       (math.cos(a) * 0.76, math.sin(a) * 0.76, 0.48)], [0.04, 0.03, 0.05], sides=5, tip=False)
    return p.build(bevel=0.003)


# ===========================================================================
# Alle Garten-Teile anlegen
# ===========================================================================
make_goal("ga_goal", 5.0, 2.0, 1.6)
make_goal("ga_goal_small", 3.0, 1.25, 1.0)
make_floodlight("ga_floodlight")
make_stand("ga_stand", 6.0)
make_board("ga_board")
make_corner_flag("ga_corner_flag")
make_bench("ga_bench")
make_orangery("ga_orangery_s", 3.4, 2.6, 2.45, 3)
make_orangery("ga_orangery_l", 5.6, 3.6, 2.6, 4)
make_greenhouse("ga_greenhouse")
make_swing("ga_swing")
make_climb_tower("ga_tower", 7)
make_seesaw("ga_seesaw")
make_spring_rider("ga_spring_rider")
make_sandbox("ga_sandbox")
make_stall("ga_stall", 2)
make_snowman("ga_snowman")
make_pole("ga_pole")
make_star("ga_star")
make_baubles("ga_baubles", 12)
make_sled("ga_sled")
make_igloo("ga_igloo")
make_snowfort("ga_snowfort")
make_hill("ga_hill")
make_raised_bed("ga_raised_bed", 4)
make_shed("ga_shed")
make_barrel("ga_barrel")
make_scarecrow("ga_scarecrow")
make_gazebo("ga_gazebo")
make_fountain("ga_fountain")
