# TinyTown – Fahrzeuge als Detail-Miniaturen (19 Modelle).
#
# Wird von make_kit.py mit exec() geladen und nutzt dessen Baukasten (Piece, role ...).
# Maße in Metern. Blender: X quer, Z oben, VORNE = -Y (im Spiel +Z). Ursprung = Mitte unten
# (Mitte zwischen vorderer und hinterer Stoßstange). Schnee legt der Shader auf alles, was nach
# oben zeigt – außer auf Autolack (Rolle Lack). Rolle Dach = Dachfarbe MIT Schnee.
#
# Rollen (Farben aus den Fahrzeug-Paletten in src/city/HouseStyle.cpp):
#   Lack = Wagenfarbe (glänzend, ohne Schnee), Dach = Dachfarbe (zweifarbig möglich, mit Schnee),
#   Akzent = Zweitfarbe (Streifen, Kotflügel beim Oldtimer, Räumschild), Kasten = Aufbau bei Lkw/RTW,
#   Laden = Rollläden (Feuerwehr), Glas = Scheiben, Metall = Chrom, Rahmen = Felgen,
#   Reifen = Reifen/Gummi/Kunststoff, Leuchte = Scheinwerfer, Ruecklicht = Rücklichter,
#   Wand = Kennzeichen/Weißwand, Tuer = Blaulicht (aus, blaues Glas), Schild = Leuchtschild (Taxi, Bus, Rundumleuchte).
#
# Länge, Breite und Scheinwerferhöhe jedes Modells stehen auch in src/game/VehicleCatalog.cpp
# (Abstände, Lichtkegel) – beide Stellen zusammen ändern. Die Ausgabe "TT_VEHICLE ..." listet sie.

_VEHICLE_INFO = []  # (name, Länge, Breite, Scheinwerferhöhe)
_CAR_DOORS = []     # Maße der Vordertür je Pkw (car_door_kit.py baut daraus die aufklappbare Tür)


# ===========================================================================
# Grundformen
# ===========================================================================
def _dense(profile, step=0.2):
    """Geschlossenes Profil verdichten, damit die Grundriss-Rundung weich wird."""
    out = []
    n = len(profile)
    for i in range(n):
        a = profile[i]
        b = profile[(i + 1) % n]
        out.append(a)
        d = math.hypot(b[0] - a[0], b[1] - a[1])
        k = int(d / step)
        for j in range(1, k):
            t = j / k
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    clean = []
    for q in out:
        if not clean or abs(q[0] - clean[-1][0]) + abs(q[1] - clean[-1][1]) > 1e-4:
            clean.append(q)
    if len(clean) > 2 and abs(clean[0][0] - clean[-1][0]) + abs(clean[0][1] - clean[-1][1]) < 1e-4:
        clean.pop()
    return clean


def _tprism(p, role_name, profile, hw_fn, smooth=False):
    """Seitenprofil (y, z) quer ausgezogen, halbe Breite je Punkt aus hw_fn(y, z):
    so werden Ecken im Grundriss rund, Flanken bauchig und Dächer schmaler."""
    va = [p.bm.verts.new((-hw_fn(y, z), y, z)) for (y, z) in profile]
    vb = [p.bm.verts.new((hw_fn(y, z), y, z)) for (y, z) in profile]
    n = len(profile)
    caps = [p.bm.faces.new(va), p.bm.faces.new(list(reversed(vb)))]
    sides = [p.bm.faces.new((va[i], va[(i + 1) % n], vb[(i + 1) % n], vb[i])) for i in range(n)]
    tri = bmesh.ops.triangulate(p.bm, faces=caps, quad_method="BEAUTY", ngon_method="EAR_CLIP")
    p._assign(sides + list(tri["faces"]), role_name, smooth=smooth, recalc=True)


def _slice(profile, y):
    """Unter- und Oberkante des Profils an der Stelle y (senkrechter Schnitt)."""
    zs = []
    n = len(profile)
    for i in range(n):
        (y0, z0), (y1, z1) = profile[i], profile[(i + 1) % n]
        if min(y0, y1) - 1e-9 <= y <= max(y0, y1) + 1e-9:
            if abs(y1 - y0) < 1e-9:
                zs += [z0, z1]
            else:
                zs.append(z0 + (z1 - z0) * (y - y0) / (y1 - y0))
    return (min(zs), max(zs)) if zs else None


_LEVELS = (0.0, 0.03, 0.09, 0.2, 0.35, 0.5, 0.65, 0.78, 0.87, 0.93, 0.97, 1.0)


def _loft(p, role_name, profile, hw_fn, step=0.1, levels=_LEVELS):
    """Karosserie aus Querschnitten: an jeder Stelle y ein Ring von der Unter- bis zur Oberkante
    des Seitenprofils, Breite je Höhe aus hw_fn(y, z). So bleiben Flanken glatt, Ecken rund."""
    ys = sorted(q[0] for q in profile)
    y_min, y_max = ys[0] + 0.004, ys[-1] - 0.004
    st = {round(y, 4) for y in ys if y_min <= y <= y_max}
    k = max(2, int((y_max - y_min) / step))
    for i in range(k + 1):
        st.add(round(y_min + (y_max - y_min) * i / k, 4))
    rings = []
    last = None
    for y in sorted(st):
        if last is not None and y - last < 0.006:
            continue
        iv = _slice(profile, y)
        if iv is None:
            continue
        zb, zt = iv
        zt = max(zt, zb + 0.002)
        left = [zb + (zt - zb) * f for f in levels]
        ring = [p.bm.verts.new((-hw_fn(y, z), y, z)) for z in left]
        ring += [p.bm.verts.new((hw_fn(y, z), y, z)) for z in reversed(left)]
        rings.append(ring)
        last = y
    faces = []
    m = len(rings[0])
    for a, b in zip(rings, rings[1:]):
        for i in range(m):
            j = (i + 1) % m
            faces.append(p.bm.faces.new((a[i], a[j], b[j], b[i])))
    faces.append(p.bm.faces.new(rings[0]))
    faces.append(p.bm.faces.new(list(reversed(rings[-1]))))
    p._assign(faces, role_name, recalc=True)


def _top_fn(top):
    """Höhe der Oberkante (Haube/Gürtellinie/Heck) an der Stelle y."""
    pts = sorted(top, key=lambda q: q[0])
    zmax = max(z for _, z in pts)

    def f(y):
        best = None
        for i in range(len(pts) - 1):
            (y0, z0), (y1, z1) = pts[i], pts[i + 1]
            if y0 - 1e-6 <= y <= y1 + 1e-6:
                z = max(z0, z1) if abs(y1 - y0) < 1e-6 else z0 + (z1 - z0) * (y - y0) / (y1 - y0)
                best = z if best is None else max(best, z)
        return best if best is not None else zmax
    return f


def _body_hw(hw, half, rr, zb, top_fn, tuck=0.05, shoulder=0.07, round_h=0.16):
    """Halbe Karosseriebreite: runde Ecken im Grundriss (Radius rr), eingezogener Schweller,
    gerundete Schulter an Haube, Gürtellinie und Kofferraum."""
    def f(y, z):
        w = hw
        if rr > 0:
            c = min(rr, max(0.0, abs(y) - (half - rr)))
            w -= rr - math.sqrt(max(0.0, rr * rr - c * c))
        if z < zb + 0.12:
            w -= tuck * (1.0 - max(0.0, z - zb) / 0.12)
        t = top_fn(y)
        if z > t - round_h:
            w -= shoulder * (min(1.0, (z - (t - round_h)) / round_h)) ** 2
        return max(w, 0.15)
    return f


def _body_profile(length, zb, arches, top):
    """Seitenprofil (y, z) der Karosserie: Unterkante mit Radläufen, dann top (von hinten nach vorne)."""
    half = length / 2
    pts = [(-half + 0.08, zb)]
    for (yc, r) in arches:                     # von vorne nach hinten
        pts.append((yc - r, zb))
        for k in range(1, 12):
            a = math.pi - math.pi * k / 12
            pts.append((yc + r * math.cos(a), zb + r * math.sin(a) * 0.95))
        pts.append((yc + r, zb))
    pts.append((half - 0.08, zb))
    pts.extend(top)
    return pts


# ===========================================================================
# Räder
# ===========================================================================
def _wheel(p, s, x_out, y, r, w, style="alloy"):
    """Ein Rad: Reifen mit runder Flanke, Felge mit Speichen/Löchern, Nabe. s = Seite (-1/+1)."""
    x_in = x_out - s * w
    p.rod("Reifen", (x_in + s * 0.025, y, r), (x_out - s * 0.025, y, r), r, segments=22, smooth=True)
    p.rod("Reifen", (x_in, y, r), (x_in + s * 0.025, y, r), r * 0.92, segments=22, smooth=True)
    p.rod("Reifen", (x_out - s * 0.025, y, r), (x_out, y, r), r * 0.92, segments=22, smooth=True)
    xf = x_out + s * 0.002          # Felgenebene (knapp vor der Reifenflanke)
    if style == "classic":
        # Weißwandreifen, verchromte Radkappe
        p.rod("Wand", (xf, y, r), (xf + s * 0.016, y, r), r * 0.84, segments=22, smooth=False)
        p.rod("Reifen", (xf, y, r), (xf + s * 0.020, y, r), r * 0.64, segments=20, smooth=False)
        p.rod("Metall", (xf, y, r), (xf + s * 0.03, y, r), r * 0.56, segments=18, smooth=True)
        p.rod("Metall", (xf, y, r), (xf + s * 0.05, y, r), r * 0.2, segments=12, smooth=True)
        return
    rim = r * 0.66
    p.rod("Rahmen", (xf - s * 0.03, y, r), (xf + s * 0.006, y, r), rim, segments=20, smooth=False)
    if style == "steel":
        # Stahlfelge: Lochkranz und große Nabe (Lkw, Transporter, Kleinwagen)
        for k in range(8):
            a = 2 * math.pi * k / 8
            c = rim * 0.62
            p.rod("Reifen", (xf, y + c * math.cos(a), r + c * math.sin(a)),
                  (xf + s * 0.010, y + c * math.cos(a), r + c * math.sin(a)), rim * 0.11, segments=6, smooth=False)
        p.rod("Metall", (xf, y, r), (xf + s * 0.05, y, r), rim * 0.38, segments=12, smooth=False)
        p.rod("Reifen", (xf, y, r), (xf + s * 0.06, y, r), rim * 0.16, segments=8, smooth=False)
        return
    n = {"alloy": 5, "multi": 10, "sport": 7}.get(style, 5)
    frac = 0.30 if n == 5 else (0.16 if n == 10 else 0.22)
    for k in range(n):
        a = 2 * math.pi * (k + 0.5) / n
        c = rim * 0.58
        m = Matrix.Translation((xf + s * 0.007, y + c * math.cos(a), r + c * math.sin(a))) @ Matrix.Rotation(a, 4, "X")
        p.box_m("Reifen", m, 0.012, rim * 0.52, rim * 2 * math.pi * frac)
    p.rod("Metall", (xf, y, r), (xf + s * 0.022, y, r), rim * 0.22, segments=10, smooth=False)
    p.rod("Metall", (xf - s * 0.05, y, r), (xf - s * 0.035, y, r), rim * 0.8, segments=16, smooth=False)  # Bremsscheibe


def _axle(p, hw, y, r, w, style, dual=False, inset=0.03):
    for s in (-1, 1):
        x_out = s * (hw - inset)
        _wheel(p, s, x_out, y, r, w, style)
        if dual:
            _wheel(p, s, x_out - s * (w + 0.03), y, r, w, style)


def _arch_liner(p, hw, y, r, zb, inner=0.3):
    """Dunkler Radkasten: was man durch den Radlauf sieht."""
    p.box("Reifen", -(hw - inner), y - r - 0.06, r * 0.45, hw - inner, y + r + 0.06, zb + r + 0.06)


def _flare(p, hw_fn, y, r, zb, role_name="Reifen", width=0.035):
    """Radlauf-Verbreiterung (Kunststoff bei SUV/Pickup) als Bogen."""
    for s in (-1, 1):
        pts = []
        for k in range(15):
            a = math.pi - math.pi * k / 14
            yy = y + (r + 0.07) * math.cos(a)
            zz = zb + (r + 0.07) * math.sin(a) * 0.95
            pts.append((s * (hw_fn(yy, zz) + 0.01), yy, zz))
        p.tube(role_name, pts, [width] * len(pts), sides=5, smooth=True, tip=False)


# ===========================================================================
# Anbauteile
# ===========================================================================
def _seam(p, hw_fn, y, z0, z1, out=0.003):
    """Fuge (Türspalt) außen auf der Flanke."""
    for s in (-1, 1):
        p.rod("Reifen", (s * (hw_fn(y, z0) + out), y, z0), (s * (hw_fn(y, z1) + out), y, z1), 0.009,
              segments=4, smooth=False)


def _handle(p, hw_fn, y, z, role_name="Metall"):
    for s in (-1, 1):
        x = hw_fn(y, z)
        p.box(role_name, s * (x - 0.005), y, z - 0.018, s * (x + 0.02), y + 0.13, z + 0.018)


def _mirrors(p, x, y, z, role_name="Lack", big=False):
    sz = 0.16 if not big else 0.30
    for s in (-1, 1):
        p.rod("Reifen", (s * (x - 0.02), y + 0.04, z), (s * (x + 0.08), y + 0.04, z + 0.02), 0.018, segments=4,
              smooth=False)
        p.box(role_name, s * (x + 0.06), y, z - sz * 0.35, s * (x + 0.17), y + 0.11, z + sz * 0.65)
        p.box("Glas", s * (x + 0.07), y + 0.11, z - sz * 0.3 + 0.015, s * (x + 0.16), y + 0.115, z + sz * 0.65 - 0.015)


def _plate(p, y, z, front=True, w=0.26, h=0.055):
    """Kennzeichen: weiß mit blauem Euro-Streifen und dunkler Schrift."""
    d = -1 if front else 1
    p.box("Wand", -w, y, z - h, w, y + d * 0.015, z + h)
    p.box("Tuer", -w + 0.005, y + d * 0.015, z - h + 0.008, -w + 0.05, y + d * 0.02, z + h - 0.008)
    for k in range(6):
        x = -w + 0.08 + k * 0.07
        p.box("Reifen", x, y + d * 0.015, z - h * 0.55, x + 0.045, y + d * 0.02, z + h * 0.55)


def _rect_lamp(p, role_name, x0, x1, y, z0, z1, front=True, depth=0.05):
    """Leuchte mit dunklem Gehäuse; die Scheibe steht etwas vor."""
    d = -1 if front else 1
    p.box("Reifen", min(x0, x1) - 0.012, y - d * depth, z0 - 0.012, max(x0, x1) + 0.012, y + d * 0.022, z1 + 0.012)
    p.box(role_name, x0, y, z0, x1, y + d * 0.03, z1)


def _round_lamp(p, role_name, x, y, z, rad, front=True, chrome=True):
    d = -1 if front else 1
    if chrome:
        p.rod("Metall", (x, y - d * 0.04, z), (x, y + d * 0.03, z), rad, segments=16, smooth=True)
    p.rod(role_name, (x, y + d * 0.02, z), (x, y + d * 0.04, z), rad * 0.82, segments=16, smooth=True)


def _wipers(p, y, z, x0, x1):
    for (xa, xb) in ((x0, x0 + 0.42), (x1 - 0.42, x1)):
        p.rod("Reifen", (xa, y, z), (xb, y + 0.02, z + 0.06), 0.011, segments=4, smooth=False)


def _lightbar(p, y, z, hw, length=0.30):
    """Blaulicht-Balken auf dem Dach (aus): Sockel + zwei blaue Hauben."""
    p.box("Metall", -hw, y - length / 2, z, hw, y + length / 2, z + 0.05)
    p.box("Reifen", -hw * 0.25, y - length / 2 + 0.03, z + 0.05, hw * 0.25, y + length / 2 - 0.03, z + 0.11)
    for s in (-1, 1):
        p.box("Tuer", s * hw * 0.3, y - length / 2 + 0.02, z + 0.05, s * (hw - 0.03), y + length / 2 - 0.02, z + 0.14)


def _beacon(p, x, y, z, role_name="Schild"):
    p.rod("Reifen", (x, y, z), (x, y, z + 0.04), 0.07, segments=10, smooth=False)
    p.rod(role_name, (x, y, z + 0.04), (x, y, z + 0.17), 0.065, 0.05, segments=10, smooth=True)


# ===========================================================================
# Pkw (Kleinwagen, Kompakt, Limousine, Kombi, SUV, Großraum, Taxi, Polizei, Sport, Luxus)
# ===========================================================================
def make_car(name, length, width, zb, r, wb, top, glass, light_z, b_pillars=(), rails=False,
             wheel="alloy", grille="mesh", lamps="rect", trim="Reifen", cladding=False, tumble=0.14,
             rr=0.30, wheel_w=0.22, front_wb=None, extras=None, antenna=True):
    p = Piece(name)
    hw, half = width / 2, length / 2
    wf = -(front_wb if front_wb is not None else wb)   # Vorderachse (vorne = -Y)
    wr = wb
    top_fn = _top_fn(top)
    hw_fn = _body_hw(hw, half, rr, zb, top_fn)
    prof = _dense(_body_profile(length, zb, [(wf, r + 0.06), (wr, r + 0.06)], top), 0.18)
    _loft(p, "Lack", prof, hw_fn)

    # --- Scheiben, Dach, Säulen -------------------------------------------------------
    y_a, y_a2, y_c2, y_c, belt, roof = glass
    gw = hw_fn(0.0, belt - 0.02) - 0.035

    def gwf(z):
        return gw - tumble * max(0.0, z - belt) / (roof - belt)
    gprof = _dense([(y_a, belt - 0.04), (y_c, belt - 0.04), (y_c2, roof), (y_a2, roof)], 0.25)
    _tprism(p, "Glas", gprof, lambda y, z: gwf(z))
    rt = gwf(roof) + 0.025
    rprof = [(y_a2 - 0.03, roof - 0.02), (y_c2 + 0.03, roof - 0.02), (y_c2 - 0.04, roof + 0.05),
             (y_c2 - 0.16, roof + 0.075), (y_a2 + 0.22, roof + 0.075), (y_a2 + 0.05, roof + 0.05)]
    _tprism(p, "Dach", rprof, lambda y, z: rt - 0.06 * max(0.0, (z - roof) / 0.075) ** 2)
    for s in (-1, 1):
        p.rod("Lack", (s * (gwf(belt) + 0.008), y_a, belt - 0.02), (s * (gwf(roof) + 0.012), y_a2, roof),
              0.045, segments=6, smooth=False)                                                  # A-Säule
        p.rod("Lack", (s * (gwf(belt) + 0.008), y_c, belt - 0.02), (s * (gwf(roof) + 0.012), y_c2, roof),
              0.065, segments=6, smooth=False)                                                  # C-Säule
        for y in b_pillars:                                                                     # B-Säulen
            p.rod("Reifen", (s * (gwf(belt) + 0.01), y, belt - 0.02), (s * (gwf(roof) + 0.012), y, roof - 0.01),
                  0.045, segments=4, smooth=False)
        # Fensterleiste unten (Chrom bei edlen Wagen) und Regenleiste oben
        p.rod(trim, (s * (gwf(belt) + 0.016), y_a + 0.06, belt - 0.025), (s * (gwf(belt) + 0.016), y_c - 0.06, belt - 0.025),
              0.014, segments=4, smooth=False)
        p.rod(trim, (s * (gwf(roof) + 0.02), y_a2 + 0.03, roof - 0.015), (s * (gwf(roof) + 0.02), y_c2 - 0.03, roof - 0.015),
              0.011, segments=4, smooth=False)
        if rails:
            p.box("Metall", s * (rt - 0.13), y_a2 + 0.2, roof + 0.10, s * (rt - 0.07), y_c2 - 0.12, roof + 0.14)
            for y in (y_a2 + 0.25, y_c2 - 0.17):
                p.box("Metall", s * (rt - 0.13), y - 0.04, roof + 0.06, s * (rt - 0.07), y + 0.04, roof + 0.14)
    if antenna:
        p.prism("Reifen", [(y_c2 - 0.32, roof + 0.07), (y_c2 - 0.08, roof + 0.07), (y_c2 - 0.12, roof + 0.13)],
                "x", -0.025, 0.025)                                                             # Haifischflosse
    _wipers(p, y_a + 0.06, belt + 0.01, -gw + 0.12, gw - 0.12)

    # --- Türen, Griffe, Spiegel ---------------------------------------------------------
    doors = [y_a + 0.08] + list(b_pillars) + [min(y_c - 0.05, wr - r - 0.08)]
    for y in doors:
        _seam(p, hw_fn, y, zb + 0.10, belt - 0.03)
    for i, y in enumerate(doors[:-1]):
        _handle(p, hw_fn, y + (0.50 if i == 0 else 0.42), belt - 0.11, "Metall" if trim == "Metall" else "Lack")
    _mirrors(p, gwf(belt + 0.06) + 0.02, y_a + 0.14, belt + 0.06)

    # --- Front -----------------------------------------------------------------------
    yf = -half + 0.02
    fw = hw_fn(-half + 0.05, light_z) - 0.08   # nutzbare halbe Breite der Front
    if lamps == "round":
        for s in (-1, 1):
            _round_lamp(p, "Leuchte", s * (fw - 0.13), yf, light_z, 0.10)
    elif lamps == "slim":
        for s in (-1, 1):
            _rect_lamp(p, "Leuchte", s * (fw - 0.36), s * (fw - 0.02), yf, light_z - 0.035, light_z + 0.035)
    else:
        for s in (-1, 1):
            _rect_lamp(p, "Leuchte", s * (fw - 0.30), s * (fw - 0.02), yf, light_z - 0.06, light_z + 0.06)
            p.box("Leuchte", s * (fw - 0.26), yf - 0.03, light_z - 0.11, s * (fw - 0.04), yf + 0.01, light_z - 0.09)  # Tagfahrlicht
    gx = fw - (0.36 if lamps != "round" else 0.30)
    if grille == "chrome":
        p.box("Metall", -gx, yf - 0.035, light_z - 0.16, gx, yf + 0.02, light_z + 0.10)
        p.box("Reifen", -gx + 0.04, yf - 0.045, light_z - 0.12, gx - 0.04, yf + 0.02, light_z + 0.06)
        for k in range(7):
            x = -gx + 0.07 + k * (2 * gx - 0.14) / 6
            p.box("Metall", x - 0.012, yf - 0.05, light_z - 0.12, x + 0.012, yf + 0.01, light_z + 0.06)
        p.ball("Metall", 0.0, yf + 0.03, light_z + 0.16, 0.035, subdiv=1, sz=0.6)               # Kühlerfigur-Knopf
    elif grille == "slim":
        p.box("Reifen", -gx, yf - 0.025, light_z - 0.03, gx, yf + 0.02, light_z + 0.03)
    else:
        p.box("Reifen", -gx, yf - 0.025, light_z - 0.09, gx, yf + 0.02, light_z + 0.05)
        for k in range(3):
            z = light_z - 0.07 + k * 0.05
            p.box("Metall" if trim == "Metall" else "Reifen", -gx + 0.02, yf - 0.035, z - 0.006, gx - 0.02, yf, z + 0.006)
    p.ball("Metall", 0.0, yf - 0.03, light_z - 0.02, 0.035, subdiv=1, sy=0.4)                     # Markenzeichen
    # Stoßfänger unten: Lufteinlass, Kennzeichen, Nebelleuchten
    p.box("Reifen", -fw + 0.08, yf - 0.03, zb + 0.03, fw - 0.08, yf + 0.03, zb + 0.10)
    _plate(p, yf - 0.03, zb + 0.16, front=True)
    for s in (-1, 1):
        p.box("Leuchte", s * (fw - 0.12) - 0.05, yf - 0.025, zb + 0.06, s * (fw - 0.12) + 0.05, yf + 0.01, zb + 0.10)

    # --- Heck --------------------------------------------------------------------------
    yr = half - 0.02
    rw = hw_fn(half - 0.05, light_z + 0.08) - 0.08
    tz = light_z + 0.10
    if lamps == "round":
        for s in (-1, 1):
            _round_lamp(p, "Ruecklicht", s * (rw - 0.12), yr, tz, 0.07, front=False)
    else:
        for s in (-1, 1):
            _rect_lamp(p, "Ruecklicht", s * (rw - 0.28), s * (rw - 0.01), yr, tz - 0.06, tz + 0.07, front=False)
            p.box("Wand", s * (rw - 0.27), yr + 0.025, tz - 0.045, s * (rw - 0.20), yr + 0.035, tz)   # Rückfahrlicht
    _plate(p, yr + 0.03, tz - 0.16, front=False)
    p.box("Reifen", -rw + 0.1, yr - 0.02, zb + 0.02, rw - 0.1, yr + 0.04, zb + 0.09)               # Diffusor
    p.rod("Metall", (-rw + 0.25, yr - 0.15, zb + 0.06), (-rw + 0.25, yr + 0.05, zb + 0.06), 0.035, segments=8)  # Auspuff
    p.rod("Reifen", (-rw + 0.25, yr + 0.045, zb + 0.06), (-rw + 0.25, yr + 0.055, zb + 0.06), 0.022, segments=8)

    # --- Räder und Unterboden --------------------------------------------------------------
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb)
    p.box("Reifen", -(hw - 0.12), wf + r, 0.16, hw - 0.12, wr - r, zb + 0.02)
    for s in (-1, 1):                                                                              # Schweller
        x = hw_fn(0.0, zb + 0.06)
        p.box("Reifen" if cladding else "Lack", s * (x - 0.03), wf + r + 0.1, zb - 0.02, s * (x + 0.012), wr - r - 0.1, zb + 0.07)
    if cladding:
        for y in (wf, wr):
            _flare(p, hw_fn, y, r, zb, "Reifen", 0.045)
    _axle(p, hw, wf, r, wheel_w, wheel)
    _axle(p, hw, wr, r, wheel_w, wheel)
    if extras:
        extras(p, dict(hw=hw, half=half, gw=gw, gwf=gwf, belt=belt, roof=roof, rt=rt, y_a=y_a, y_a2=y_a2,
                       y_c=y_c, y_c2=y_c2, hw_fn=hw_fn, zb=zb, r=r, wf=wf, wr=wr, yf=yf, yr=yr, light_z=light_z))
    _CAR_DOORS.append(dict(name=name, hw_fn=hw_fn, gwf=gwf, y0=doors[0], y1=doors[1], zb=zb, belt=belt, roof=roof,
                           y_a=y_a, y_a2=y_a2, y_c=y_c, y_c2=y_c2))
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.012)


# --- Sonderteile über extras ----------------------------------------------------------
def _taxi_extras(p, c):
    """Taxischild auf dem Dach (leuchtet) mit Sockel."""
    y = (c["y_a2"] + c["y_c2"]) / 2 - 0.1
    z = c["roof"] + 0.075
    p.box("Reifen", -0.30, y - 0.07, z, 0.30, y + 0.07, z + 0.03)
    p.prism("Schild", [(y - 0.09, z + 0.03), (y + 0.09, z + 0.03), (y + 0.05, z + 0.17), (y - 0.05, z + 0.17)], "x", -0.28, 0.28)
    p.box("Reifen", -0.2, y - 0.093, z + 0.075, 0.2, y + 0.093, z + 0.12)                     # Schriftfeld


def _police_extras(p, c):
    _lightbar(p, c["y_a2"] + 0.38, c["roof"] + 0.075, 0.58, length=0.26)
    hw_fn = c["hw_fn"]
    # breiter Streifen in der Zweitfarbe über die ganze Flanke
    n = 12
    y_start, y_end = -c["half"] + 0.45, c["half"] - 0.45
    for s in (-1, 1):
        for k in range(n):
            y0 = y_start + k * (y_end - y_start) / n
            y1 = y0 + (y_end - y_start) / n
            z0, z1 = c["zb"] + 0.20, c["zb"] + 0.40
            if any(abs(y - w) < c["r"] + 0.1 for w in (c["wf"], c["wr"]) for y in (y0, y1)):
                z0 = c["zb"] + c["r"] + 0.12
            x = max(hw_fn(y0, z1), hw_fn(y1, z1), hw_fn(y0, z0), hw_fn(y1, z0)) + 0.002
            if z1 > z0:
                p.box("Akzent", s * (x - 0.02), y0, z0, s * (x + 0.004), y1, z1)
    p.box("Akzent", -0.5, c["yf"] - 0.04, c["zb"] + 0.02, 0.5, c["yf"] - 0.02, c["zb"] + 0.05)


def _sport_extras(p, c):
    """Heckflügel, seitliche Lufteinlässe, Doppelrohr."""
    y = c["yr"] - 0.20
    z = c["light_z"] + 0.24
    p.prism("Lack", [(y - 0.14, z + 0.10), (y + 0.16, z + 0.11), (y + 0.16, z + 0.135), (y - 0.14, z + 0.12)],
            "x", -c["hw"] + 0.12, c["hw"] - 0.12)
    for s in (-1, 1):
        p.box("Reifen", s * 0.45 - 0.03, y - 0.02, z - 0.02, s * 0.45 + 0.03, y + 0.06, z + 0.11)
        x = c["hw_fn"](c["wr"] - 0.7, c["zb"] + 0.3)
        p.prism("Reifen", [(c["wr"] - 1.05, c["zb"] + 0.20), (c["wr"] - 0.5, c["zb"] + 0.20), (c["wr"] - 0.55, c["zb"] + 0.42)],
                "x", s * (x - 0.03), s * (x + 0.006))
    for x in (c["hw"] - 0.45, c["hw"] - 0.60):
        p.rod("Metall", (x, c["yr"] - 0.1, c["zb"] + 0.07), (x, c["yr"] + 0.06, c["zb"] + 0.07), 0.04, segments=10)


# ===========================================================================
# Pickup
# ===========================================================================
def make_pickup(name):
    length, width, zb, r, light_z = 5.40, 1.95, 0.42, 0.40, 0.86
    hw, half = width / 2, length / 2
    wf, wr = -1.72, 1.62
    bed0, rim, floor = 0.50, 1.18, 0.84   # Ladefläche hinter der Kabine ab y = bed0
    top = [(2.70, 0.60), (2.72, floor), (bed0, floor), (bed0, 1.20), (-1.35, 1.20), (-2.40, 1.12),
           (-2.66, 1.05), (-2.72, 0.80), (-2.70, 0.55)]
    p = Piece(name)
    top_fn = _top_fn(top)
    hw_fn = _body_hw(hw, half, 0.22, zb, top_fn, shoulder=0.04)
    _loft(p, "Lack", _dense(_body_profile(length, zb, [(wf, r + 0.08), (wr, r + 0.08)], top), 0.18), hw_fn)
    # Ladefläche: dunkle Wanne, Bordwände mit gerundeter Oberkante, Heckklappe
    p.box("Reifen", -(hw - 0.08), bed0 + 0.02, floor - 0.01, hw - 0.08, half - 0.08, floor + 0.012)
    for k in range(5):
        x = -(hw - 0.2) + k * (2 * hw - 0.4) / 4
        p.box("Reifen", x - 0.03, bed0 + 0.05, floor + 0.012, x + 0.03, half - 0.1, floor + 0.03)    # Rippen
    for s in (-1, 1):
        x = hw_fn(1.6, floor - 0.2)
        p.box("Lack", s * (x - 0.075), bed0, floor - 0.05, s * (x - 0.005), half - 0.03, rim)
        p.rod("Lack", (s * (x - 0.04), bed0, rim), (s * (x - 0.04), half - 0.03, rim), 0.04, segments=8)
    p.box("Lack", -(hw - 0.06), half - 0.09, 0.60, hw - 0.06, half - 0.01, rim)                    # Heckklappe
    p.rod("Lack", (-(hw - 0.06), half - 0.05, rim), (hw - 0.06, half - 0.05, rim), 0.04, segments=8)
    p.box("Metall", -0.18, half - 0.012, rim - 0.12, 0.18, half + 0.008, rim - 0.07)                  # Griff
    # Doppelkabine
    y_a, y_a2, y_c2, y_c, belt, roof = -1.30, -0.62, 0.28, bed0 - 0.02, 1.20, 1.84
    gw = hw_fn(0.0, belt - 0.02) - 0.04

    def gwf(z):
        return gw - 0.12 * max(0.0, z - belt) / (roof - belt)
    _tprism(p, "Glas", _dense([(y_a, belt - 0.04), (y_c, belt - 0.04), (y_c, roof - 0.04), (y_c2, roof), (y_a2, roof)], 0.25),
            lambda y, z: gwf(z))
    rt = gwf(roof) + 0.02
    _tprism(p, "Dach", [(y_a2 - 0.03, roof - 0.02), (y_c + 0.01, roof - 0.02), (y_c + 0.01, roof + 0.05),
                        (y_a2 + 0.2, roof + 0.07), (y_a2 + 0.05, roof + 0.05)], lambda y, z: rt)
    for s in (-1, 1):
        p.rod("Lack", (s * (gwf(belt) + 0.008), y_a, belt), (s * (gwf(roof) + 0.012), y_a2, roof), 0.05, segments=6, smooth=False)
        p.box("Lack", s * (gwf(belt) + 0.02) - 0.05, y_c - 0.14, belt - 0.02, s * (gwf(belt) + 0.02) + 0.05, y_c + 0.01, roof)
        p.rod("Reifen", (s * (gwf(belt) + 0.01), -0.28, belt), (s * (gwf(roof) + 0.012), -0.28, roof), 0.045, segments=4, smooth=False)
    p.box("Reifen", -gw + 0.1, y_c + 0.005, belt + 0.08, gw - 0.1, y_c + 0.03, roof - 0.12)            # Heckscheibe
    p.box("Glas", -gw + 0.14, y_c + 0.02, belt + 0.12, gw - 0.14, y_c + 0.035, roof - 0.16)
    for y in (y_a + 0.08, -0.28, y_c - 0.04):
        _seam(p, hw_fn, y, zb + 0.10, belt - 0.03)
    for y in (y_a + 0.5, 0.05):
        _handle(p, hw_fn, y, belt - 0.12, "Reifen")
    _mirrors(p, gwf(belt + 0.08) + 0.02, y_a + 0.14, belt + 0.08, "Reifen", big=True)
    _wipers(p, y_a + 0.05, belt + 0.01, -gw + 0.12, gw - 0.12)
    # Front: hoher Grill, Stoßfänger
    yf = -half + 0.02
    for s in (-1, 1):
        _rect_lamp(p, "Leuchte", s * (hw - 0.44), s * (hw - 0.14), yf, light_z - 0.07, light_z + 0.07)
    p.box("Reifen", -0.50, yf - 0.03, light_z - 0.16, 0.50, yf + 0.02, light_z + 0.14)
    for k in range(4):
        z = light_z - 0.12 + k * 0.08
        p.box("Metall", -0.48, yf - 0.045, z - 0.012, 0.48, yf - 0.01, z + 0.012)
    p.box("Metall", -(hw - 0.08), yf - 0.08, zb + 0.02, hw - 0.08, yf + 0.04, zb + 0.18)
    _plate(p, yf - 0.08, zb + 0.10, front=True)
    # Heck: hohe Rücklichter, Stoßstange, Anhängerkupplung
    yr = half - 0.02
    for s in (-1, 1):
        _rect_lamp(p, "Ruecklicht", s * (hw - 0.14), s * (hw - 0.03), yr, rim - 0.40, rim - 0.06, front=False)
    p.box("Metall", -(hw - 0.06), yr - 0.04, zb + 0.02, hw - 0.06, yr + 0.08, zb + 0.16)
    _plate(p, yr + 0.01, zb + 0.30, front=False)
    p.rod("Metall", (0, yr + 0.08, zb), (0, yr + 0.22, zb), 0.03, segments=8)
    p.ball("Metall", 0, yr + 0.22, zb + 0.05, 0.04)
    # Räder, Verbreiterungen, Trittbretter
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb)
        _flare(p, hw_fn, y, r, zb, "Reifen", 0.05)
    p.box("Reifen", -(hw - 0.12), wf + r, 0.22, hw - 0.12, wr - r, zb + 0.02)
    for s in (-1, 1):
        p.box("Metall", s * (hw - 0.05), wf + r + 0.12, zb - 0.06, s * (hw + 0.06), wr - r - 0.12, zb - 0.02)
    _axle(p, hw, wf, r, 0.27, "steel", inset=0.0)
    _axle(p, hw, wr, r, 0.27, "steel", inset=0.0)
    _CAR_DOORS.append(dict(name=name, hw_fn=hw_fn, gwf=gwf, y0=y_a + 0.08, y1=-0.28, zb=zb, belt=belt, roof=roof,
                           y_a=y_a, y_a2=y_a2, y_c=y_c, y_c2=y_c2))
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.012)


# ===========================================================================
# Oldtimer (Fünfziger-Jahre-Limousine, zweifarbig, freistehende Kotflügel)
# ===========================================================================
def make_classic(name):
    """Pontonform der Fünfziger: rundliche Karosserie, Dach und Säulen in der Zweitfarbe,
    Zierfeld (Akzent) zwischen Chromleisten, Chromgrill, Rundscheinwerfer, Weißwandreifen."""
    length, width, zb, r, light_z = 4.40, 1.78, 0.32, 0.35, 0.72
    hw, half = width / 2, length / 2
    wf, wr = -1.30, 1.36
    p = Piece(name)
    top = [(2.16, 0.42), (2.20, 0.56), (2.17, 0.76), (2.02, 0.86), (1.30, 0.92), (-0.60, 0.94), (-1.60, 0.90),
           (-2.05, 0.82), (-2.18, 0.70), (-2.20, 0.50), (-2.16, 0.40)]
    top_fn = _top_fn(top)
    hw_fn = _body_hw(hw, half, 0.50, zb, top_fn, tuck=0.09, shoulder=0.13, round_h=0.28)
    _loft(p, "Lack", _dense(_body_profile(length, zb, [(wf, r + 0.09), (wr, r + 0.09)], top), 0.15), hw_fn)
    # Kabine mit runder Dachlinie (Dach in der Zweitfarbe)
    y_a, y_a2, y_c2, y_c, belt, roof = -0.60, -0.18, 0.78, 1.25, 0.93, 1.50
    gw = hw_fn(0.0, belt - 0.02) - 0.06

    def gwf(z):
        return gw - 0.18 * max(0.0, z - belt) / (roof - belt)
    _tprism(p, "Glas", _dense([(y_a, belt - 0.03), (y_c, belt - 0.03), (y_c2, roof), (y_a2, roof)], 0.2), lambda y, z: gwf(z))
    rt = gwf(roof) + 0.03
    roofp = [(y_a2 - 0.05, roof - 0.03), (y_c2 + 0.08, roof - 0.03), (y_c2 - 0.05, roof + 0.06), (y_c2 - 0.25, roof + 0.10),
             (y_a2 + 0.30, roof + 0.10), (y_a2 + 0.05, roof + 0.06)]
    _tprism(p, "Dach", roofp, lambda y, z: rt - 0.1 * max(0.0, (z - roof) / 0.1) ** 2)
    for s in (-1, 1):
        p.rod("Dach", (s * (gwf(belt) + 0.01), y_a, belt), (s * (gwf(roof) + 0.015), y_a2, roof), 0.04, segments=6, smooth=False)
        p.rod("Dach", (s * (gwf(belt) + 0.01), y_c, belt), (s * (gwf(roof) + 0.015), y_c2, roof), 0.09, segments=6, smooth=False)
        p.rod("Metall", (s * (gwf(belt) + 0.01), 0.25, belt), (s * (gwf(roof) + 0.015), 0.25, roof), 0.03, segments=4, smooth=False)
        p.rod("Metall", (s * (gwf(belt) + 0.02), y_a, belt - 0.02), (s * (gwf(belt) + 0.02), y_c, belt - 0.02), 0.016, segments=4)
        # Zierfeld zwischen zwei Chromleisten (läuft nach hinten schmaler zu)
        n = 14
        for k in range(n):
            y0 = -1.75 + k * 3.6 / n
            y1 = y0 + 3.6 / n
            z1 = 0.70
            z0 = 0.56 + 0.10 * k / (n - 1)
            if any(abs(y - w) < r + 0.14 for w in (wf, wr) for y in (y0, y1)):
                z0 = max(z0, zb + r + 0.14)
            if z1 - z0 < 0.02:
                continue
            x = max(hw_fn(y0, z0), hw_fn(y1, z0), hw_fn(y0, z1), hw_fn(y1, z1)) + 0.002
            p.box("Akzent", s * (x - 0.02), y0, z0, s * (x + 0.004), y1, z1)
        p.rod("Metall", (s * (hw_fn(-1.75, 0.71) + 0.012), -1.75, 0.71), (s * (hw_fn(1.85, 0.71) + 0.012), 1.85, 0.71), 0.012, segments=4)
    for y in (-0.55, 0.30, 1.15):
        _seam(p, hw_fn, y, zb + 0.12, belt - 0.03)
    _handle(p, hw_fn, -0.1, belt - 0.1)
    _handle(p, hw_fn, 0.72, belt - 0.1)
    for s in (-1, 1):
        p.rod("Metall", (s * (gw + 0.04), y_a + 0.1, belt + 0.02), (s * (gw + 0.13), y_a + 0.1, belt + 0.06), 0.015, segments=4)
        p.ball("Metall", s * (gw + 0.15), y_a + 0.1, belt + 0.08, 0.05, subdiv=1)
    _wipers(p, y_a + 0.05, belt + 0.01, -gw + 0.1, gw - 0.1)
    # Front: stehender Chromgrill, Rundscheinwerfer, Chromstoßstange mit Hörnern
    yf = -half + 0.02
    p.box("Metall", -0.30, yf - 0.06, zb + 0.20, 0.30, yf + 0.06, 0.80)
    for k in range(8):
        x = -0.245 + k * 0.07
        p.box("Reifen", x - 0.017, yf - 0.075, zb + 0.25, x + 0.017, yf - 0.02, 0.76)
    p.ball("Metall", 0.0, yf + 0.14, 0.86, 0.05, subdiv=2, sy=2.0, sz=0.7)                      # Kühlerfigur
    fw = hw_fn(yf + 0.1, light_z) - 0.06
    for s in (-1, 1):
        _round_lamp(p, "Leuchte", s * (fw - 0.14), yf + 0.05, light_z, 0.115)
        p.box("Leuchte", s * (fw - 0.30) - 0.05, yf - 0.02, zb + 0.20, s * (fw - 0.30) + 0.05, yf + 0.03, zb + 0.26)   # Blinker
    p.rod("Metall", (-hw + 0.04, yf - 0.06, zb + 0.06), (hw - 0.04, yf - 0.06, zb + 0.06), 0.065, segments=12)
    for s in (-1, 1):
        p.rod("Metall", (s * 0.36, yf - 0.12, zb), (s * 0.36, yf - 0.12, zb + 0.20), 0.04, segments=8)
    _plate(p, yf - 0.13, zb + 0.15, front=True)
    # Heck
    yr = half - 0.02
    rw = hw_fn(yr - 0.1, light_z) - 0.06
    for s in (-1, 1):
        _round_lamp(p, "Ruecklicht", s * (rw - 0.10), yr - 0.05, light_z - 0.02, 0.06, front=False)
    p.rod("Metall", (-hw + 0.04, yr + 0.06, zb + 0.06), (hw - 0.04, yr + 0.06, zb + 0.06), 0.065, segments=12)
    _plate(p, yr, zb + 0.30, front=False)
    p.rod("Metall", (0.45, yr - 0.1, zb - 0.04), (0.45, yr + 0.15, zb - 0.04), 0.03, segments=8)
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb, inner=0.32)
    p.box("Reifen", -(hw - 0.15), wf, 0.16, hw - 0.15, wr, zb + 0.04)
    _axle(p, hw, wf, r, 0.2, "classic", inset=0.06)
    _axle(p, hw, wr, r, 0.2, "classic", inset=0.06)
    _CAR_DOORS.append(dict(name=name, hw_fn=hw_fn, gwf=gwf, y0=-0.55, y1=0.30, zb=zb, belt=belt, roof=roof,
                           y_a=y_a, y_a2=y_a2, y_c=y_c, y_c2=y_c2))
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.012)


# ===========================================================================
# Kastenwagen, Rettungswagen
# ===========================================================================
def make_van(name, ambulance=False):
    """Kastenwagen: kurze Haube, steile Scheibe, hoher Laderaum. Rettungswagen: Kofferaufbau."""
    length, width, zb, r, light_z = (5.2, 1.98, 0.30, 0.34, 0.72) if not ambulance else (6.0, 2.10, 0.32, 0.36, 0.78)
    half, hw = length / 2, width / 2
    f = -half
    wf, wr = f + 0.85, (half - 1.05 if not ambulance else half - 1.55)
    p = Piece(name)
    cab_end = -0.95 if not ambulance else -1.05
    if not ambulance:
        top = [(half, 0.42), (half + 0.01, 0.55), (half, 2.12), (half - 0.10, 2.22), (-1.30, 2.22), (-1.48, 2.14),
               (-2.04, 1.20), (-2.50, 1.02), (-2.62, 0.80), (-2.62, 0.46), (-2.58, 0.38)]
        y_w0, y_w1, zw1 = -2.04, -1.48, 2.12
    else:
        top = [(half, 0.44), (half + 0.01, 0.55), (half, 1.25), (cab_end + 0.1, 1.25), (cab_end + 0.1, 2.30), (-2.05, 2.30),
               (-2.23, 2.20), (f + 0.55, 1.24), (f + 0.08, 1.04), (f - 0.02, 0.80), (f - 0.02, 0.48), (f + 0.02, 0.40)]
        y_w0, y_w1, zw1 = f + 0.55, -2.23, 2.18
    top_fn = _top_fn(top)
    hw_fn = _body_hw(hw - (0.06 if ambulance else 0.0), half, 0.20, zb, top_fn, shoulder=0.05)
    _loft(p, "Lack", _dense(_body_profile(length, zb, [(wf, r + 0.07), (wr, r + 0.07)], top), 0.18), hw_fn)
    gx = hw_fn(-1.5, 1.6) - 0.09
    zw0 = 1.24
    p.prism("Glas", [(y_w0 - 0.03, zw0), (y_w1 - 0.03, zw1), (y_w1 + 0.02, zw1 - 0.02), (y_w0 + 0.02, zw0 - 0.03)],
            "x", -gx, gx)
    _wipers(p, y_w0 + 0.05, zw0 + 0.04, -hw + 0.2, hw - 0.2)
    if not ambulance:
        p.box("Dach", -(hw - 0.08), -1.32, 2.215, hw - 0.08, half - 0.06, 2.245)
        for y in (-0.6, 0.4, 1.4):                                                              # Sicken im Dach
            p.box("Dach", -(hw - 0.14), y, 2.24, hw - 0.14, y + 0.08, 2.26)
    else:
        p.box("Dach", -(hw - 0.1), -2.05, 2.295, hw - 0.1, cab_end + 0.05, 2.325)
        _lightbar(p, -1.75, 2.32, hw - 0.25, length=0.22)
    for s in (-1, 1):
        x = hw_fn(-1.3, 1.6)
        p.box("Glas", s * (x - 0.005), (-1.92 if not ambulance else -2.10), 1.26, s * (x + 0.012), cab_end - 0.08, 1.95)
        if not ambulance:
            p.box("Akzent", s * (x - 0.005), -0.80, 0.98, s * (x + 0.012), half - 0.05, 1.22)          # Streifen
            p.box("Akzent", s * (x - 0.005), -0.80, 1.36, s * (x + 0.012), half - 0.05, 1.42)
            p.box("Reifen", s * (x - 0.005), -0.30, 0.42, s * (x + 0.014), -0.27, 2.05)                # Schiebetür
            p.box("Metall", s * (x - 0.005), -0.25, 1.95, s * (x + 0.014), 1.0, 1.98)                  # Schiene
    _seam(p, hw_fn, cab_end, zb + 0.1, 2.05 if not ambulance else 1.2)
    _seam(p, hw_fn, -2.05 if not ambulance else -2.3, zb + 0.15, 1.2)
    _handle(p, hw_fn, cab_end - 0.25, 1.12, "Reifen")
    _mirrors(p, hw_fn(-1.9, 1.35) + 0.02, -1.95 if not ambulance else -2.2, 1.45, "Reifen", big=True)
    yf = -half + 0.02
    fw = hw_fn(yf + 0.03, light_z) - 0.08
    for s in (-1, 1):
        _rect_lamp(p, "Leuchte", s * (fw - 0.34), s * (fw - 0.02), yf, light_z - 0.07, light_z + 0.07)
    p.box("Reifen", -(fw - 0.40), yf - 0.025, light_z - 0.10, fw - 0.40, yf + 0.02, light_z + 0.06)
    for k in range(3):
        z = light_z - 0.075 + k * 0.05
        p.box("Metall", -(fw - 0.42), yf - 0.035, z - 0.006, fw - 0.42, yf, z + 0.006)
    p.box("Reifen", -(fw + 0.02), yf - 0.06, zb + 0.04, fw + 0.02, yf + 0.06, zb + 0.22)            # Stoßfänger
    _plate(p, yf - 0.06, zb + 0.14, front=True)
    if ambulance:
        # Kofferaufbau mit Warnstreifen, Seitenfenster, Türen und Blaulichtern an den Ecken
        k0, k1 = cab_end + 0.06, half - 0.02
        bw = hw + 0.02
        _tprism(p, "Kasten", _dense([(k0, 1.22), (k1, 1.22), (k1, 2.75), (k0 + 0.05, 2.75)], 0.3),
                lambda y, z: bw - 0.04 * min(1.0, max(0.0, z - 2.65) / 0.1))
        for s in (-1, 1):
            p.box("Akzent", s * (bw - 0.004), k0 + 0.04, 1.40, s * (bw + 0.01), k1 - 0.04, 1.62)          # Warnstreifen
            p.box("Akzent", s * (bw - 0.004), k0 + 0.04, 2.48, s * (bw + 0.01), k1 - 0.04, 2.56)
            p.box("Glas", s * (bw - 0.004), k0 + 0.3, 1.85, s * (bw + 0.01), k0 + 1.1, 2.25)
            p.box("Reifen", s * (bw - 0.004), k0 + 1.5, 1.22, s * (bw + 0.012), k0 + 1.53, 2.42)        # Seitentür
            p.box("Reifen", s * (bw - 0.004), k0 + 2.45, 1.22, s * (bw + 0.012), k0 + 2.48, 2.42)
            p.box("Tuer", s * (bw - 0.18), k1 - 0.18, 2.75, s * bw, k1 - 0.02, 2.86)                   # Blaulicht hinten
            p.box("Tuer", s * (bw - 0.18), k0 + 0.02, 2.75, s * bw, k0 + 0.18, 2.86)
            p.box("Glas", s * 0.15, k1 + 0.005, 1.95, s * 0.40, k1 + 0.02, 2.35)                       # Heckfenster
            p.box("Akzent", s * 0.02, k1 + 0.004, 1.40, s * (bw - 0.05), k1 + 0.015, 1.62)
        p.box("Reifen", -0.004, k1 - 0.01, 1.26, 0.004, k1 + 0.02, 2.65)
        p.box("Metall", -(hw - 0.1), k1 - 0.1, zb + 0.05, hw - 0.1, k1 + 0.16, zb + 0.12)          # Trittstufe
    yr = half - 0.02
    for s in (-1, 1):
        _rect_lamp(p, "Ruecklicht", s * (hw - 0.22), s * (hw - 0.04), yr + (0.02 if ambulance else 0.0), 0.62, 1.02, front=False)
    if not ambulance:
        p.box("Reifen", -0.01, half - 0.01, 0.48, 0.01, half + 0.02, 2.06)                          # Fuge Hecktüren
        for s in (-1, 1):
            p.box("Metall", s * 0.08, half, 1.10, s * 0.16, half + 0.04, 1.16)
            p.box("Glas", s * 0.12, half - 0.005, 1.45, s * (hw - 0.2), half + 0.012, 1.95)
    p.box("Reifen", -(hw - 0.06), yr - 0.04, zb + 0.04, hw - 0.06, yr + 0.08, zb + 0.20)
    _plate(p, yr + 0.08, zb + 0.32, front=False)
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb)
    p.box("Reifen", -(hw - 0.12), wf + r, 0.18, hw - 0.12, wr - r, zb + 0.02)
    _axle(p, hw, wf, r, 0.24, "steel")
    _axle(p, hw, wr, r, 0.24, "steel")
    _dy0 = -2.05 if not ambulance else -2.3
    _gx = hw_fn(-1.3, 1.6)
    _wy0 = -1.92 if not ambulance else -2.10   # Vorderkante Seitenfenster
    _CAR_DOORS.append(dict(name=name, hw_fn=hw_fn, gwf=lambda z, _gx=_gx: _gx, y0=_dy0, y1=cab_end, zb=zb, belt=1.26,
                           roof=1.975, y_a=_wy0 - 0.05, y_a2=_wy0 - 0.05, y_c=cab_end + 1.0, y_c2=cab_end + 1.0))
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.015)


# ===========================================================================
# Lkw (Koffer, Müllwagen, Winterdienst, Feuerwehr)
# ===========================================================================
def _truck_cab(p, yf, hw, zb, cab_len, top, light_z, crew=False, beacon=None):
    """Frontlenker-Fahrerhaus mit großer Scheibe, Tür(en), Spiegeln am Bügel, Grill und Stoßfänger."""
    y1 = yf + cab_len
    prof = _dense([(yf + 0.02, zb), (y1, zb), (y1, top), (yf + 0.22, top), (yf + 0.06, top - 0.12), (yf, top - 0.95),
                   (yf - 0.02, zb + 0.45)], 0.15)
    tf = _top_fn([(yf - 0.05, top - 0.12), (y1, top)])
    hw_fn = _body_hw(hw, 100.0, 0.0, zb, tf, shoulder=0.06, round_h=0.14)

    def cab_hw(y, z):
        c = min(0.22, max(0.0, (yf + 0.22) - y))                  # runde Ecken vorne
        return hw_fn(y, z) - (0.22 - math.sqrt(max(0.0, 0.22 ** 2 - c * c)))
    _loft(p, "Lack", prof, cab_hw)
    p.box("Dach", -(hw - 0.1), yf + 0.25, top - 0.005, hw - 0.1, y1 - 0.06, top + 0.03)
    # Frontscheibe
    zw0, zw1 = top - 0.95, top - 0.18
    p.prism("Glas", [(yf - 0.012, zw0), (yf + 0.05, zw1), (yf + 0.08, zw1), (yf + 0.03, zw0)], "x", -(hw - 0.12), hw - 0.12)
    p.box("Lack", -0.02, yf - 0.012, zw0, 0.02, yf + 0.06, zw1)                                    # Mittelsteg
    _wipers(p, yf - 0.02, zw0 + 0.03, -hw + 0.25, hw - 0.25)
    p.prism("Lack", [(yf - 0.02, top - 0.12), (yf - 0.22, top - 0.10), (yf - 0.22, top - 0.13), (yf + 0.04, top - 0.16)],
            "x", -(hw - 0.08), hw - 0.08)                                                        # Sonnenblende
    for k in range(4):
        x = -0.45 + k * 0.3
        p.box("Leuchte", x - 0.05, yf - 0.20, top - 0.10, x + 0.05, yf - 0.14, top - 0.07)           # Umrissleuchten
    door_end = yf + (cab_len * 0.5 if crew else cab_len - 0.15)
    for s in (-1, 1):
        p.box("Glas", s * (hw - 0.004), yf + 0.18, zw0 + 0.02, s * (hw + 0.012), door_end - 0.1, zw1 - 0.05)
        if crew:
            p.box("Glas", s * (hw - 0.004), door_end + 0.1, zw0 + 0.02, s * (hw + 0.012), y1 - 0.15, zw1 - 0.05)
        p.box("Reifen", s * (hw - 0.004), door_end - 0.02, zb + 0.15, s * (hw + 0.012), door_end + 0.01, top - 0.1)
        p.box("Metall", s * (hw - 0.004), door_end - 0.3, zw0 - 0.18, s * (hw + 0.016), door_end - 0.12, zw0 - 0.14)
        # Trittstufen
        p.box("Metall", s * (hw - 0.25), yf + 0.25, zb - 0.25, s * (hw - 0.02), door_end - 0.2, zb - 0.21)
        p.box("Metall", s * (hw - 0.25), yf + 0.25, zb - 0.55, s * (hw - 0.02), door_end - 0.2, zb - 0.51)
        # Spiegel am Bügel
        x0, x1 = s * (hw - 0.02), s * (hw + 0.28)
        p.rod("Reifen", (x0, yf + 0.25, zw1 - 0.05), (x1, yf + 0.05, zw1 - 0.05), 0.022, segments=4, smooth=False)
        p.rod("Reifen", (x0, yf + 0.25, zw0 + 0.05), (x1, yf + 0.05, zw0 + 0.15), 0.022, segments=4, smooth=False)
        p.box("Reifen", x1 - s * 0.05, yf - 0.02, zw0 + 0.05, x1 + s * 0.05, yf + 0.10, zw1 - 0.02)
        p.box("Glas", x1 - s * 0.045, yf + 0.10, zw0 + 0.08, x1 + s * 0.045, yf + 0.105, zw1 - 0.05)
    # Grill, Logo, Scheinwerfer im Stoßfänger
    p.box("Reifen", -(hw - 0.35), yf - 0.03, zb + 0.45, hw - 0.35, yf + 0.02, zw0 - 0.08)
    for k in range(5):
        z = zb + 0.50 + k * (zw0 - zb - 0.62) / 4
        p.box("Lack", -(hw - 0.37), yf - 0.04, z - 0.015, hw - 0.37, yf - 0.01, z + 0.015)
    p.ball("Metall", 0.0, yf - 0.04, zw0 - 0.18, 0.06, subdiv=1, sy=0.3)
    p.box("Reifen", -(hw - 0.02), yf - 0.10, zb - 0.10, hw - 0.02, yf + 0.15, zb + 0.32)            # Stoßfänger
    for s in (-1, 1):
        _rect_lamp(p, "Leuchte", s * (hw - 0.45), s * (hw - 0.10), yf - 0.10, light_z - 0.08, light_z + 0.06)
    _plate(p, yf - 0.10, zb + 0.0, front=True)
    if beacon:
        for s in (-1, 1):
            _beacon(p, s * (hw - 0.3), yf + 0.45, top + 0.03, beacon)
    _CAR_DOORS.append(dict(name=p.name, hw_fn=cab_hw, gwf=lambda z, _hw=hw: _hw, y0=yf + 0.20, y1=door_end, zb=zb,
                           belt=zw0 + 0.02, roof=zw1 - 0.025, y_a=yf + 0.12, y_a2=yf + 0.12, y_c=door_end + 1.0,
                           y_c2=door_end + 1.0))
    return y1


def _chassis(p, hw, y0, y1, zb, r, wheels, dual_from=1, style="steel", tank=True, guards=True):
    """Leiterrahmen, Tank, Kotflügel und Räder (vordere Achse einfach, hintere zwillingsbereift)."""
    for s in (-1, 1):
        p.box("Reifen", s * 0.45 - 0.08, y0, zb - 0.32, s * 0.45 + 0.08, y1, zb - 0.06)
    if tank:
        x = -(hw - 0.35)
        p.rod("Metall", (x, wheels[0] + r + 0.4, zb - 0.32), (x, wheels[0] + r + 1.1, zb - 0.32), 0.22,
              segments=14, smooth=True)
        p.rod("Reifen", (x - 0.1, wheels[0] + r + 0.6, zb - 0.12), (x - 0.1, wheels[0] + r + 0.62, zb - 0.12), 0.05, segments=6)
    p.box("Metall", -(hw - 0.15), y1 - 0.06, zb - 0.48, hw - 0.15, y1 + 0.02, zb - 0.38)              # Unterfahrschutz
    for i, y in enumerate(wheels):
        dual = i >= dual_from
        _axle(p, hw, y, r, 0.30, style, dual=dual, inset=0.02 if not dual else 0.0)
        if guards and dual:
            for s in (-1, 1):
                p.prism("Reifen", [(y - r - 0.12, r * 2 + 0.06), (y + r + 0.12, r * 2 + 0.06), (y + r + 0.12, r * 2 + 0.1),
                                   (y - r - 0.12, r * 2 + 0.1)], "x", s * (hw + 0.01), s * (hw - 0.68))
                p.box("Reifen", s * (hw + 0.01), y + r + 0.1, r * 0.8, s * (hw - 0.68), y + r + 0.12, r * 2 + 0.08)


def _rear_lights(p, hw, yr, z):
    for s in (-1, 1):
        _rect_lamp(p, "Ruecklicht", s * (hw - 0.40), s * (hw - 0.05), yr, z - 0.07, z + 0.07, front=False)


def make_truck_box(name):
    """Koffer-Lkw (7,5 t): Fahrerhaus + Kofferaufbau in eigener Farbe mit Streifen."""
    length, width, zb, r, light_z = 7.6, 2.45, 1.0, 0.48, 1.08
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.12
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 1.75, 2.85, light_z)
    k0, k1 = y1 + 0.12, half - 0.02
    _tprism(p, "Kasten", [(k0, zb + 0.05), (k1, zb + 0.05), (k1, 3.55), (k0, 3.55)], lambda y, z: hw)
    p.box("Kasten", -(hw - 0.05), k0 - 0.04, 2.9, hw - 0.05, k0 + 0.02, 3.6)
    for s in (-1, 1):
        p.box("Akzent", s * (hw - 0.004), k0 + 0.1, zb + 0.30, s * (hw + 0.012), k1 - 0.1, zb + 0.55)
        p.box("Akzent", s * (hw - 0.004), k0 + 0.1, 3.25, s * (hw + 0.012), k1 - 0.1, 3.32)
        for y in (k0 + 0.02, k1 - 0.02):
            p.box("Metall", s * (hw - 0.03), y - 0.04, zb + 0.05, s * (hw + 0.02), y + 0.04, 3.55)        # Eckprofile
        p.box("Metall", s * (hw - 0.004), k0, zb + 0.02, s * (hw + 0.012), k1, zb + 0.08)
    p.box("Metall", -hw, k1 - 0.04, 3.50, hw, k1 + 0.02, 3.56)
    p.box("Reifen", -0.005, k1, zb + 0.12, 0.005, k1 + 0.02, 3.45)                                 # Hecktüren
    for x in (-0.55, -0.15, 0.15, 0.55):
        p.rod("Metall", (x, k1 + 0.03, zb + 0.15), (x, k1 + 0.03, 3.42), 0.018, segments=5)          # Verschlussstangen
    _rear_lights(p, hw, k1 + 0.02, zb - 0.15)
    _plate(p, k1 + 0.02, zb - 0.35, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, k1, zb, r, [yf + 1.0, half - 1.6])
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.015)


def make_truck_garbage(name):
    """Müllwagen: Pressaufbau mit Schüttung hinten, Warnstreifen, Rundumleuchten."""
    length, width, zb, r, light_z = 8.4, 2.5, 1.0, 0.50, 1.08
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.12
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 2.1, 2.85, light_z, crew=True, beacon="Schild")
    k0, k1 = y1 + 0.12, half - 1.25
    _tprism(p, "Kasten", _dense([(k0, zb + 0.05), (k1, zb + 0.05), (k1, 3.45), (k0 + 0.15, 3.30), (k0, 3.1)], 0.3),
            lambda y, z: hw - 0.06 - 0.10 * min(1.0, max(0.0, z - 3.0) / 0.45))
    for s in (-1, 1):
        x = hw - 0.06
        for k in range(5):
            y = k0 + 0.4 + k * (k1 - k0 - 0.8) / 4
            p.box("Kasten", s * (x - 0.01), y - 0.05, zb + 0.1, s * (x + 0.04), y + 0.05, 3.2)          # Versteifungen
        p.box("Akzent", s * (x + 0.035), k0 + 0.1, zb + 0.25, s * (x + 0.05), k1 - 0.1, zb + 0.5)
    # Schüttung (Heckteil, schräg)
    h0 = k1 + 0.02
    _tprism(p, "Metall", [(h0, zb - 0.1), (h0 + 1.05, zb + 0.15), (h0 + 1.15, zb + 0.9), (h0 + 0.55, 3.35), (h0, 3.4)],
            lambda y, z: hw - 0.1)
    p.box("Reifen", -(hw - 0.2), h0 + 0.95, zb + 0.2, hw - 0.2, h0 + 1.12, zb + 0.85)                # Einfüllöffnung
    for k in range(6):                                                                            # Warnmarkierung
        x = -hw + 0.15 + k * (2 * hw - 0.3) / 6
        p.box("Akzent" if k % 2 == 0 else "Ruecklicht", x, h0 + 1.14, zb + 0.95, x + (2 * hw - 0.3) / 6, h0 + 1.17, zb + 1.15)
    for s in (-1, 1):
        p.box("Metall", s * (hw - 0.25) - 0.25, h0 + 1.1, zb - 0.35, s * (hw - 0.25) + 0.25, h0 + 1.35, zb - 0.30)  # Trittbretter
        p.rod("Metall", (s * (hw - 0.05), h0 + 1.25, zb - 0.3), (s * (hw - 0.05), h0 + 1.25, zb + 1.2), 0.025, segments=6)
        _beacon(p, s * (hw - 0.25), h0 + 0.3, 3.4, "Schild")
    _rear_lights(p, hw - 0.1, h0 + 1.17, zb + 0.25)
    _plate(p, h0 + 1.16, zb - 0.1, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, h0 + 0.9, zb, r, [yf + 1.05, half - 2.4, half - 1.1])
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.015)


def make_truck_plow(name):
    """Winterdienst: Räumschild vorne, Streuautomat (Trichter) hinten, gelbe Rundumleuchten."""
    length, width, zb, r, light_z = 8.0, 2.5, 1.0, 0.50, 1.08
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.85                                     # Platz für das Schild vorne
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 1.8, 2.9, light_z, beacon="Schild")
    # Räumschild: gewölbt (unten und oben weiter vorn), Halterung, Begrenzungsstäbe
    front = []
    for k in range(10):
        t = k / 9
        front.append((-half + 0.05 + 0.20 * math.sin(math.pi * t), 0.10 + t * 0.95))
    back = [(y + 0.06, z) for (y, z) in reversed(front)]
    p.prism("Akzent", front + back, "x", -hw - 0.2, hw + 0.2)
    for k in range(5):                                                                              # Warnstreifen
        x = -hw - 0.1 + k * (2 * hw + 0.2) / 5
        p.box("Reifen", x, -half + 0.04, 0.88, x + 0.2, -half + 0.075, 1.0)
    p.box("Reifen", -(hw + 0.2), -half + 0.03, 0.03, hw + 0.2, -half + 0.13, 0.12)                  # Gummileiste
    for s in (-1, 1):
        p.rod("Metall", (s * 0.6, -half + 0.3, 0.55), (s * 0.6, yf + 0.05, zb - 0.05), 0.06, segments=6)
        p.rod("Metall", (s * 0.9, -half + 0.3, 0.35), (s * 0.5, yf + 0.05, zb - 0.25), 0.05, segments=6)
        p.box("Wand", s * (hw + 0.1) - 0.03, -half + 0.2, 1.0, s * (hw + 0.1) + 0.03, -half + 0.26, 1.75)  # Begrenzungsstab
        p.box("Ruecklicht", s * (hw + 0.1) - 0.032, -half + 0.198, 1.45, s * (hw + 0.1) + 0.032, -half + 0.262, 1.55)
    # Streuer: Trichter auf der Pritsche
    k0, k1 = y1 + 0.12, half - 0.5
    p.box("Reifen", -(hw - 0.05), k0, zb - 0.05, hw - 0.05, k1, zb + 0.1)
    _tprism(p, "Kasten", [(k0 + 0.05, zb + 0.1), (k1 - 0.05, zb + 0.1), (k1, 2.55), (k0, 2.55)],
            lambda y, z: 0.45 + (hw - 0.55) * min(1.0, max(0.0, (z - zb - 0.1) / 1.0)))
    p.box("Kasten", -(hw - 0.05), k0 - 0.02, 2.5, hw - 0.05, k1 + 0.02, 2.6)                         # Rand oben
    p.box("Metall", -(hw - 0.2), k0 + 0.1, 2.55, hw - 0.2, k1 - 0.1, 2.58)                          # Gitter
    for k in range(9):
        y = k0 + 0.2 + k * (k1 - k0 - 0.4) / 8
        p.box("Reifen", -(hw - 0.2), y - 0.015, 2.58, hw - 0.2, y + 0.015, 2.6)
    for s in (-1, 1):
        p.box("Akzent", s * (hw - 0.06), k0 + 0.1, 2.3, s * (hw - 0.03), k1 - 0.1, 2.42)
    p.cyl("Metall", zb - 0.6, zb - 0.5, 0.35, 0.35, segments=14, y=half - 0.25)                      # Streuteller
    p.box("Metall", -0.08, half - 0.45, zb - 0.5, 0.08, half - 0.15, zb + 0.15)
    _rear_lights(p, hw, half - 0.02, zb - 0.15)
    p.box("Reifen", -(hw - 0.05), half - 0.5, zb - 0.3, hw - 0.05, half - 0.02, zb - 0.0)
    _plate(p, half - 0.02, zb - 0.38, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, half - 0.3, zb, r, [yf + 1.0, half - 1.5])
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.015)


def make_truck_fire(name):
    """Löschfahrzeug: Mannschaftskabine, Aufbau mit Rollläden, Steckleiter auf dem Dach, Blaulicht (aus)."""
    length, width, zb, r, light_z = 8.2, 2.5, 1.0, 0.50, 1.08
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.12
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 2.6, 2.95, light_z, crew=True)
    _lightbar(p, yf + 0.55, 2.98, hw - 0.3, length=0.26)
    k0, k1 = y1 + 0.1, half - 0.02
    _tprism(p, "Kasten", [(k0, zb), (k1, zb), (k1, 3.1), (k0, 3.1)], lambda y, z: hw - 0.02)
    n = 3
    for s in (-1, 1):
        for k in range(n):
            y0 = k0 + 0.12 + k * (k1 - k0 - 0.24) / n
            y2 = y0 + (k1 - k0 - 0.24) / n - 0.1
            p.box("Laden", s * (hw - 0.03), y0, zb + 0.35, s * hw, y2, 2.85)                         # Rollladen
            z = zb + 0.42
            while z < 2.8:
                p.box("Metall", s * (hw - 0.005), y0, z, s * (hw + 0.004), y2, z + 0.012)
                z += 0.12
            p.box("Metall", s * (hw - 0.005), (y0 + y2) / 2 - 0.15, zb + 0.4, s * (hw + 0.006), (y0 + y2) / 2 + 0.15, zb + 0.44)
        p.box("Akzent", s * (hw - 0.01), k0, zb + 0.05, s * (hw + 0.012), k1, zb + 0.28)            # weißer Streifen
        p.box("Akzent", s * (hw - 0.04), yf + 0.3, zb + 0.05, s * (hw - 0.03), y1 - 0.05, zb + 0.28)
        p.box("Tuer", s * (hw - 0.2), k1 - 0.2, 3.1, s * (hw - 0.02), k1 - 0.04, 3.22)
    # Steckleiter und Schlauchhaspel auf dem Dach
    p.box("Metall", -(hw - 0.1), k0, 3.1, hw - 0.1, k1, 3.14)
    for x in (-0.95, -0.35):
        p.box("Metall", x - 0.03, k0 - 1.2, 3.25, x + 0.03, k1 - 0.2, 3.31)
        p.box("Metall", x + 0.47, k0 - 1.2, 3.25, x + 0.53, k1 - 0.2, 3.31)
        y = k0 - 1.1
        while y < k1 - 0.25:
            p.box("Metall", x, y - 0.015, 3.26, x + 0.5, y + 0.015, 3.30)
            y += 0.3
    for y in (k0 + 0.4, k1 - 0.6):
        p.box("Metall", -1.0, y - 0.04, 3.14, 0.2, y + 0.04, 3.26)
    p.rod("Lack", (0.55, k1 - 0.9, 3.42), (0.85, k1 - 0.9, 3.42), 0.27, segments=16)
    p.rod("Metall", (0.5, k1 - 0.9, 3.42), (0.9, k1 - 0.9, 3.42), 0.08, segments=8)
    # Heck: Pumpenbedienstand (Rollladen), Warnmarkierung
    p.box("Laden", -(hw - 0.2), k1 - 0.01, zb + 0.35, hw - 0.2, k1 + 0.02, 2.8)
    for k in range(8):
        x = -hw + 0.05 + k * (2 * hw - 0.1) / 8
        p.box("Akzent" if k % 2 == 0 else "Ruecklicht", x, k1, zb + 0.02, x + (2 * hw - 0.1) / 8, k1 + 0.03, zb + 0.3)
    _rear_lights(p, hw, k1 + 0.03, zb - 0.15)
    _plate(p, k1 + 0.03, zb - 0.38, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, k1, zb, r, [yf + 1.05, half - 1.9], tank=False)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.015)


# ===========================================================================
# Stadtbus
# ===========================================================================
def make_bus(name):
    """Niederflurbus: Fensterband, zwei Doppeltüren, Zielanzeige, Klimaanlage, gerundetes Dach."""
    length, width, zb, r, light_z = 10.0, 2.45, 0.36, 0.50, 0.85
    half, hw = length / 2, width / 2
    wf, wr = -3.25, 2.75
    p = Piece(name)
    top = [(5.0, 0.46), (5.03, 0.62), (5.0, 2.82), (4.88, 2.96), (-4.84, 2.96), (-4.98, 2.84), (-5.04, 0.62),
           (-5.0, 0.46)]
    top_fn = _top_fn(top)
    hw_fn = _body_hw(hw, half, 0.25, zb, top_fn, shoulder=0.10, round_h=0.25)
    _loft(p, "Lack", _dense(_body_profile(length, zb, [(wf, r + 0.08), (wr, r + 0.08)], top), 0.25), hw_fn)
    p.box("Dach", -(hw - 0.18), -4.70, 2.955, hw - 0.18, 4.75, 2.985)
    x = hw_fn(0.0, 1.8)
    for s in (-1, 1):
        p.box("Glas", s * (x - 0.005), -4.35, 1.10, s * (x + 0.012), 4.55, 2.55)
        y = -4.35
        while y <= 4.56:
            p.box("Lack", s * (x + 0.012), y - 0.06, 1.08, s * (x + 0.03), y + 0.06, 2.57)
            y += 1.27
        p.box("Akzent", s * (x - 0.005), -4.95, 0.62, s * (x + 0.012), 4.95, 0.95)                    # Zierband unten
        p.box("Reifen", s * (x + 0.012), -4.35, 2.55, s * (x + 0.03), 4.55, 2.60)
    # Türen rechts (Fahrtrichtung -Y: rechts = -X), mit Mittelholm und Gummidichtung
    for (y0, y1) in ((-4.55, -3.65), (-0.05, 1.20)):
        x0, x1 = -(x + 0.03), -(x - 0.005)
        p.box("Reifen", x0 - 0.004, y0 - 0.04, 0.40, x1, y1 + 0.04, 2.58)
        p.box("Glas", x0 - 0.008, y0, 0.44, x1, y1, 2.52)
        p.box("Metall", x0 - 0.012, (y0 + y1) / 2 - 0.02, 0.44, x1, (y0 + y1) / 2 + 0.02, 2.52)
        for yy in (y0 + 0.08, y1 - 0.08):
            p.box("Metall", x0 - 0.014, yy - 0.01, 0.9, x0 - 0.004, yy + 0.01, 2.2)
    # Front: große Scheibe, Zielanzeige, Scheibenwischer
    p.box("Glas", -(hw - 0.12), -5.04, 1.05, hw - 0.12, -4.98, 2.52)
    p.box("Reifen", -0.85, -5.045, 2.56, 0.85, -5.0, 2.84)
    p.box("Schild", -0.80, -5.05, 2.59, 0.80, -5.0, 2.81)
    for xw in (-0.55, 0.25):
        p.rod("Reifen", (xw, -5.055, 1.12), (xw + 0.4, -5.055, 1.62), 0.015, segments=4, smooth=False)
    p.box("Glas", -0.95, 4.99, 1.65, 0.95, 5.03, 2.55)
    p.box("Schild", -0.45, 5.0, 2.62, 0.45, 5.04, 2.80)
    p.box("Metall", -0.75, 0.3, 2.96, 0.75, 2.5, 3.22)                                         # Klimaanlage
    p.box("Reifen", -0.6, 0.45, 3.22, 0.6, 2.35, 3.24)
    for y in (0.6, 1.4, 2.2):
        p.cyl("Reifen", 3.22, 3.25, 0.22, 0.22, segments=12, y=y)
    _plate(p, -5.03, 0.62, front=True)
    _plate(p, 5.02, 0.75, front=False)
    for s in (-1, 1):
        _rect_lamp(p, "Leuchte", s * (hw - 0.50), s * (hw - 0.14), -5.0, light_z - 0.07, light_z + 0.07)
        _rect_lamp(p, "Ruecklicht", s * (hw - 0.34), s * (hw - 0.12), 5.0, light_z - 0.05, light_z + 0.35, front=False)
    p.box("Reifen", -(hw - 0.55), -5.02, light_z - 0.12, hw - 0.55, -4.95, light_z + 0.08)
    for s in (-1, 1):                                                                           # Spiegel an Armen
        x0 = s * (hw - 0.02)
        x1 = s * (hw + 0.30)
        p.rod("Reifen", (x0, -4.9, 2.4), (x1, -5.1, 2.3), 0.025, segments=4, smooth=False)
        p.box("Reifen", x1 - s * 0.05, -5.16, 1.95, x1 + s * 0.05, -5.06, 2.32)
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb, inner=0.35)
    p.box("Reifen", -(hw - 0.14), wf + r, 0.22, hw - 0.14, wr - r, zb + 0.02)
    _axle(p, hw, wf, r, 0.3, "steel")
    _axle(p, hw, wr, r, 0.3, "steel")
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.02)


# ===========================================================================
# Die Modelle (das Spiel sucht sie über den Namen, siehe src/game/VehicleCatalog.cpp)
# ===========================================================================
_SEDAN_TOP = [(2.32, 0.38), (2.35, 0.50), (2.33, 0.80), (2.18, 0.90), (1.62, 0.92), (-0.85, 0.92), (-1.40, 0.85),
              (-2.20, 0.78), (-2.34, 0.66), (-2.35, 0.45), (-2.31, 0.36)]
_SEDAN_GLASS = (-0.85, -0.15, 0.98, 1.62, 0.92, 1.45)
_WAGON_TOP = [(2.35, 0.38), (2.38, 0.50), (2.37, 0.90), (2.24, 0.94), (-0.85, 0.94), (-1.40, 0.86), (-2.22, 0.78),
              (-2.36, 0.66), (-2.38, 0.45), (-2.34, 0.36)]
_WAGON_GLASS = (-0.85, -0.15, 2.12, 2.26, 0.94, 1.48)

# Kleinwagen: kurzes Fließheck, runde Scheinwerfer, Stahlfelgen
make_car("car_small", 3.70, 1.68, 0.27, 0.30, 1.20,
         [(1.85, 0.36), (1.88, 0.50), (1.86, 0.90), (1.74, 0.94), (-0.55, 0.92), (-1.10, 0.84), (-1.72, 0.76),
          (-1.86, 0.64), (-1.88, 0.44), (-1.84, 0.35)],
         (-0.55, -0.02, 1.38, 1.78, 0.92, 1.46), 0.66, b_pillars=(0.55,), lamps="round", rr=0.32, wheel="steel",
         front_wb=1.18)
# Kompaktwagen (Fließheck)
make_car("car_compact", 4.25, 1.78, 0.28, 0.32, 1.32,
         [(2.10, 0.37), (2.13, 0.50), (2.11, 0.90), (2.00, 0.95), (-0.70, 0.93), (-1.30, 0.85), (-1.98, 0.77),
          (-2.12, 0.65), (-2.13, 0.45), (-2.09, 0.36)],
         (-0.70, -0.08, 1.45, 1.98, 0.93, 1.47), 0.68, b_pillars=(0.38,), rr=0.32)
make_car("car_sedan", 4.70, 1.82, 0.28, 0.33, 1.42, _SEDAN_TOP, _SEDAN_GLASS, 0.68, b_pillars=(0.38,))
make_car("car_wagon", 4.75, 1.82, 0.28, 0.33, 1.44, _WAGON_TOP, _WAGON_GLASS, 0.68, b_pillars=(0.38, 1.40), rails=True)
# SUV: hoch, Kunststoff-Radläufe, Reling
make_car("car_suv", 4.65, 1.90, 0.42, 0.38, 1.40,
         [(2.30, 0.52), (2.33, 0.66), (2.32, 1.10), (2.20, 1.15), (-0.80, 1.13), (-1.40, 1.07), (-2.18, 1.00),
          (-2.32, 0.88), (-2.33, 0.62), (-2.29, 0.50)],
         (-0.80, -0.12, 2.05, 2.20, 1.13, 1.72), 0.86, b_pillars=(0.40, 1.35), rails=True, cladding=True,
         wheel_w=0.25, wheel="multi")
# Großraum-Kleinbus: kurze Nase, hohes Dach, viele Fenster
make_car("van_minibus", 4.95, 1.92, 0.30, 0.34, 1.55,
         [(2.45, 0.40), (2.48, 0.52), (2.47, 1.00), (2.40, 1.04), (-1.70, 1.04), (-2.30, 0.90), (-2.46, 0.78),
          (-2.48, 0.50), (-2.44, 0.38)],
         (-1.70, -1.15, 2.38, 2.42, 1.04, 1.94), 0.74, b_pillars=(-0.55, 0.55, 1.55), rr=0.25, tumble=0.10,
         wheel="steel", wheel_w=0.24, front_wb=1.62)
make_car("car_taxi", 4.70, 1.82, 0.28, 0.33, 1.42, _SEDAN_TOP, _SEDAN_GLASS, 0.68, b_pillars=(0.38,),
         extras=_taxi_extras, antenna=False)
make_car("car_police", 4.75, 1.82, 0.28, 0.33, 1.44, _WAGON_TOP, _WAGON_GLASS, 0.68, b_pillars=(0.38, 1.40),
         extras=_police_extras, antenna=False)
# Sportwagen: flach, breit, große Räder, Heckflügel
make_car("car_sports", 4.40, 1.94, 0.20, 0.34, 1.32,
         [(2.18, 0.30), (2.21, 0.44), (2.19, 0.72), (2.0, 0.80), (1.1, 0.86), (-0.55, 0.84), (-1.30, 0.70),
          (-2.08, 0.56), (-2.20, 0.46), (-2.21, 0.34), (-2.17, 0.27)],
         (-0.55, 0.15, 0.85, 1.85, 0.84, 1.24), 0.58, rr=0.38, tumble=0.18, wheel="sport", wheel_w=0.27,
         lamps="slim", grille="slim", extras=_sport_extras, front_wb=1.25, antenna=False)
# Luxuslimousine: lang, Chromgrill, Chromleisten
make_car("car_luxury", 5.20, 1.92, 0.30, 0.36, 1.62,
         [(2.57, 0.40), (2.60, 0.52), (2.58, 0.86), (2.42, 0.95), (1.82, 0.98), (-0.95, 0.98), (-1.55, 0.92),
          (-2.44, 0.86), (-2.58, 0.72), (-2.60, 0.48), (-2.56, 0.38)],
         (-0.95, -0.22, 1.12, 1.82, 0.98, 1.52), 0.70, b_pillars=(0.45,), rr=0.28, trim="Metall", grille="chrome",
         wheel="multi", wheel_w=0.24)
make_classic("car_classic")
make_pickup("car_pickup")
make_van("van_delivery")
make_van("van_ambulance", ambulance=True)
make_truck_box("truck_box")
make_truck_garbage("truck_garbage")
make_truck_plow("truck_plow")
make_truck_fire("truck_fire")
make_bus("bus_city")
for _info in _VEHICLE_INFO:
    print("TT_VEHICLE %s L=%.2f B=%.2f Licht=%.2f" % _info)
