# TinyTown – Ampeln und Verkehrsschilder als Miniatur-Modelle.
#
# Wird von make_kit.py mit exec() geladen und nutzt dessen Baukasten (Piece, role ...).
# Maße in Metern. Blender: X rechts, Z oben, Schildseite / Lichtseite = -Y (im Spiel +Z, zum Fahrer).
#
# Rollen (Farben aus der Palette "Verkehrszeichen"):
#   Lack = Signalrot, Wand = Weiß, Akzent = Gelb, Reifen = Schwarz (Pfeile, Schrift), Metall = Pfosten/Rückseite,
#   Rahmen = Ampelgehäuse/Mast (anthrazit), Tuer = Lichtscheiben (dunkel; die leuchtende setzt das Spiel als Leuchtstern).
#
# tl_pole:  Mast, 1 m hoch (das Spiel streckt ihn in die Höhe)
# tl_arm:   Ausleger von x = 0 bis x = 1 (das Spiel streckt ihn über die Fahrstreifen)
# tl_head:  Signalgeber, Mitte im Ursprung; Lampen bei z = +0.3 (rot), 0 (gelb), -0.3 (grün)

SIGN_Y = -0.045      # Vorderkante des Pfostens
LAYER = 0.008        # Dicke einer Schildlage


def _post(p, top=2.45):
    p.cyl("Metall", 0.0, top, 0.035, 0.035, segments=10)
    p.cyl("Metall", top, top + 0.03, 0.04, 0.03, segments=10)       # Kappe
    p.cyl("Metall", 0.0, 0.08, 0.06, 0.05, segments=10)             # Fuß


def _plate(p, role_name, pts, layer):
    """Ebene Schildlage (Umriss in x/z) vor dem Pfosten; layer 0 = hinten."""
    y1 = SIGN_Y - layer * LAYER
    y0 = y1 - LAYER
    p.prism(role_name, pts, "y", y0, y1)


def _shrink(pts, k):
    cx = sum(x for x, _ in pts) / len(pts)
    cz = sum(z for _, z in pts) / len(pts)
    return [(cx + (x - cx) * k, cz + (z - cz) * k) for x, z in pts]


def _ngon(cx, cz, r, n, start):
    return [(cx + r * math.cos(start + 2 * math.pi * k / n), cz + r * math.sin(start + 2 * math.pi * k / n))
            for k in range(n)]


def _bar(p, role_name, x0, z0, x1, z1, layer, w):
    """Strich (Pfeil, Buchstabe) von (x0,z0) nach (x1,z1) mit Breite w."""
    dx, dz = x1 - x0, z1 - z0
    length = math.hypot(dx, dz)
    if length < 1e-6:
        return
    nx, nz = -dz / length * w / 2, dx / length * w / 2
    _plate(p, role_name, [(x0 - nx, z0 - nz), (x1 - nx, z1 - nz), (x1 + nx, z1 + nz), (x0 + nx, z0 + nz)], layer)


def _back(p, pts):
    """Graue Rückseite (etwas hinter der ersten Lage), damit das Schild von hinten nicht farbig ist."""
    p.prism("Metall", pts, "y", SIGN_Y + 0.004, SIGN_Y + 0.012)


def make_sign_yield():
    p = Piece("sign_yield")
    _post(p, 2.0)
    top = 2.42
    outer = [(-0.45, top), (0.45, top), (0.0, top - 0.78)]
    _back(p, outer)
    _plate(p, "Lack", outer, 0)
    _plate(p, "Wand", _shrink(outer, 0.64), 1)
    return p.build(bevel=0.004)


def make_sign_priority():
    p = Piece("sign_priority")
    _post(p, 1.85)
    c = 2.1
    outer = [(0.0, c + 0.42), (0.42, c), (0.0, c - 0.42), (-0.42, c)]
    _back(p, outer)
    _plate(p, "Wand", outer, 0)
    _plate(p, "Reifen", _shrink(outer, 0.93), 1)
    _plate(p, "Wand", _shrink(outer, 0.89), 2)
    _plate(p, "Akzent", _shrink(outer, 0.62), 3)
    return p.build(bevel=0.004)


def _letters(p, text, cx, cz, h, w, gap, stroke, layer):
    total = len(text) * w + (len(text) - 1) * gap
    x = cx - total / 2
    s = stroke
    for ch in text:
        x0, x1, z0, z1, zm = x, x + w, cz - h / 2, cz + h / 2, cz
        bars = []
        if ch == "S":
            bars = [(x0, z1 - s / 2, x1, z1 - s / 2), (x0 + s / 2, zm, x0 + s / 2, z1), (x0, zm, x1, zm),
                    (x1 - s / 2, z0, x1 - s / 2, zm), (x0, z0 + s / 2, x1, z0 + s / 2)]
        elif ch == "T":
            bars = [(x0, z1 - s / 2, x1, z1 - s / 2), ((x0 + x1) / 2, z0, (x0 + x1) / 2, z1)]
        elif ch == "O":
            bars = [(x0, z1 - s / 2, x1, z1 - s / 2), (x0, z0 + s / 2, x1, z0 + s / 2),
                    (x0 + s / 2, z0, x0 + s / 2, z1), (x1 - s / 2, z0, x1 - s / 2, z1)]
        elif ch == "P":
            bars = [(x0 + s / 2, z0, x0 + s / 2, z1), (x0, z1 - s / 2, x1, z1 - s / 2), (x0, zm, x1, zm),
                    (x1 - s / 2, zm, x1 - s / 2, z1)]
        for (a, b, c, d) in bars:
            _bar(p, "Wand", a, b, c, d, layer, s)
        x += w + gap


def make_sign_stop():
    p = Piece("sign_stop")
    _post(p, 1.8)
    c = 2.1
    outer = _ngon(0.0, c, 0.42, 8, math.pi / 8)
    _back(p, outer)
    _plate(p, "Lack", outer, 0)
    _plate(p, "Wand", _ngon(0.0, c, 0.395, 8, math.pi / 8), 1)
    _plate(p, "Lack", _ngon(0.0, c, 0.37, 8, math.pi / 8), 2)
    _letters(p, "STOP", 0.0, c, 0.17, 0.115, 0.03, 0.036, 3)
    return p.build(bevel=0.003)


def make_sign_no(name, kind):
    """Rundes Verbotsschild: roter Ring, schwarzer Pfeil, roter Schrägbalken."""
    p = Piece(name)
    _post(p, 1.8)
    c = 2.1
    _back(p, _ngon(0.0, c, 0.40, 24, 0.0))
    _plate(p, "Lack", _ngon(0.0, c, 0.40, 24, 0.0), 0)
    _plate(p, "Wand", _ngon(0.0, c, 0.31, 24, 0.0), 1)
    sw = 0.07
    if kind == "straight":
        _bar(p, "Reifen", 0.0, c - 0.22, 0.0, c + 0.08, 2, sw)
        _plate(p, "Reifen", [(-0.11, c + 0.06), (0.11, c + 0.06), (0.0, c + 0.22)], 2)
    else:
        sgn = -1.0 if kind == "left" else 1.0
        x = -0.06 * sgn
        _bar(p, "Reifen", x, c - 0.22, x, c + 0.06 + sw / 2, 2, sw)
        _bar(p, "Reifen", x - sgn * sw / 2, c + 0.06, x + sgn * 0.15, c + 0.06, 2, sw)
        tip = x + sgn * 0.28
        _plate(p, "Reifen", [(x + sgn * 0.14, c + 0.17), (tip, c + 0.06), (x + sgn * 0.14, c - 0.05)], 2)
    # Schrägbalken von oben links nach unten rechts
    _bar(p, "Lack", -0.22, c + 0.22, 0.22, c - 0.22, 3, 0.075)
    return p.build(bevel=0.003)


def make_tl_pole():
    p = Piece("tl_pole")
    p.cyl("Rahmen", 0.0, 1.0, 0.085, 0.075, segments=12, smooth=True)
    p.cyl("Rahmen", 0.995, 1.0, 0.09, 0.09, segments=12)
    return p.build()


def make_tl_arm():
    p = Piece("tl_arm")
    p.rod("Rahmen", (0.0, 0.0, 0.0), (1.0, 0.0, 0.0), 0.065, segments=10, smooth=True)
    return p.build()


def make_tl_head():
    p = Piece("tl_head")
    hw, hd, hh = 0.16, 0.12, 0.48
    # Kontrastblende hinten: schwarz mit weißem Rand
    p.box("Wand", -0.29, hd + 0.005, -0.62, 0.29, hd + 0.02, 0.62)
    p.box("Reifen", -0.27, hd - 0.002, -0.60, 0.27, hd + 0.006, 0.60)
    # Gehäuse
    p.box("Rahmen", -hw, -hd, -hh, hw, hd, hh)
    for z in (0.3, 0.0, -0.3):
        # Lichtscheibe und Schute (Blendschutz) darüber
        p.rod("Tuer", (0.0, -hd + 0.004, z), (0.0, -hd - 0.012, z), 0.095, segments=16, smooth=False)
        p.box("Rahmen", -0.115, -hd - 0.17, z + 0.105, 0.115, -hd, z + 0.122)
        for s in (-1, 1):
            xa, xb = sorted((s * 0.105, s * 0.122))
            p.box("Rahmen", xa, -hd - 0.12, z - 0.02, xb, -hd, z + 0.122)
    # Halter oben (am Ausleger) und hinten (am Mast)
    p.cyl("Rahmen", hh, hh + 0.14, 0.025, 0.025, segments=8)
    return p.build(bevel=0.006)


make_tl_pole()
make_tl_arm()
make_tl_head()
make_sign_yield()
make_sign_priority()
make_sign_stop()
make_sign_no("sign_no_left", "left")
make_sign_no("sign_no_right", "right")
make_sign_no("sign_no_straight", "straight")
