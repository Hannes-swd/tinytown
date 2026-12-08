# TinyTown – Fahrzeuge (Kleinwagen, Limousine, Kombi, Lieferwagen, Stadtbus) als Miniatur-Modelle.
#
# Wird von make_kit.py mit exec() geladen und nutzt dessen Baukasten (Piece, role ...).
# Maße in Metern. Blender: X quer, Z oben, VORNE = -Y (im Spiel +Z). Ursprung = Mitte unten
# (Mitte zwischen vorderer und hinterer Stoßstange). Schnee legt der Shader aufs Dach.
#
# Rollen (Farben aus den Paletten "Fahrzeug", "Lieferwagen", "Bus"):
#   Lack = Wagenfarbe (ohne Schnee), Dach = Wagenfarbe mit Schnee, Akzent = Zweitfarbe (Streifen), Glas = Scheiben, Metall = Chrom/Stoßstangen,
#   Rahmen = Felgen, Reifen = Reifen/Kühlergrill/Gummi, Leuchte = Scheinwerfer, Ruecklicht = Rücklichter,
#   Schild = Zielanzeige (Bus, leuchtet).
#
# Höhe der Scheinwerfer muss zu main.cpp kVehicleLightHeight passen:
#   car_small 0.62, car_sedan 0.64, car_wagon 0.64, van_delivery 0.72, bus_city 0.85


def _body_profile(length, zb, arches, top):
    """Seitenprofil (y, z) der Karosserie: Unterkante mit Radläufen, dann top (von hinten nach vorne)."""
    half = length / 2
    pts = [(-half + 0.08, zb)]
    for (yc, r) in arches:                     # von vorne nach hinten
        pts.append((yc - r, zb))
        for k in range(1, 10):
            a = math.pi - math.pi * k / 10
            pts.append((yc + r * math.cos(a), zb + r * math.sin(a) * 0.95))
        pts.append((yc + r, zb))
    pts.append((half - 0.08, zb))
    pts.extend(top)
    return pts


def _wheels(p, half_w, wheel_ys, r, tyre_w=0.22):
    for y in wheel_ys:
        for s in (-1, 1):
            x_out = s * (half_w - 0.02)
            x_in = s * (half_w - 0.02 - tyre_w)
            p.rod("Reifen", (x_in, y, r), (x_out, y, r), r, segments=16, smooth=True)
            p.rod("Rahmen", (x_out, y, r), (x_out + s * 0.012, y, r), r * 0.58, segments=12, smooth=False)
            p.rod("Metall", (x_out + s * 0.012, y, r), (x_out + s * 0.03, y, r), r * 0.16, segments=8, smooth=False)


def _lights(p, length, half_w, light_z, front_wide=0.30, rear_wide=0.30):
    half = length / 2
    for s in (-1, 1):
        xa, xb = sorted((s * (half_w - 0.12), s * (half_w - 0.12 - front_wide)))
        p.box("Leuchte", xa, -half - 0.03, light_z - 0.06, xb, -half + 0.08, light_z + 0.06)
        xa, xb = sorted((s * (half_w - 0.10), s * (half_w - 0.10 - rear_wide)))
        p.box("Ruecklicht", xa, half - 0.08, light_z + 0.02, xb, half + 0.03, light_z + 0.14)


def _bumpers(p, length, half_w, z0, z1, depth=0.12):
    half = length / 2
    p.box("Metall", -half_w + 0.06, -half - 0.07, z0, half_w - 0.06, -half + depth, z1)
    p.box("Metall", -half_w + 0.06, half - depth, z0, half_w - 0.06, half + 0.07, z1)


def _greenhouse(p, half_w, y_a, y_a2, y_c2, y_c, belt, roof, b_pillars=(), roof_rails=False):
    """Scheiben (Glas) mit Dach und Säulen: Windschutzscheibe y_a->y_a2, Heck y_c2->y_c."""
    gw = half_w - 0.09
    p.prism("Glas", [(y_a, belt - 0.02), (y_c, belt - 0.02), (y_c2, roof), (y_a2, roof)], "x", -gw, gw)
    # Dach (Rolle Dach = Wagenfarbe, bekommt Schnee), etwas über die Scheiben
    p.prism("Dach", [(y_a2 - 0.03, roof - 0.03), (y_c2 + 0.03, roof - 0.03), (y_c2 - 0.02, roof + 0.07),
                     (y_a2 + 0.06, roof + 0.07)], "x", -(gw + 0.015), gw + 0.015)
    for s in (-1, 1):
        x = s * (gw + 0.005)
        p.rod("Lack", (x, y_a, belt), (x, y_a2, roof), 0.05, segments=6, smooth=False)      # A-Säule
        p.rod("Lack", (x, y_c, belt), (x, y_c2, roof), 0.07, segments=6, smooth=False)      # C-Säule
        for y in b_pillars:                                                                 # B-Säule
            xa, xb = sorted((s * (gw - 0.02), s * (gw + 0.03)))
            p.box("Lack", xa, y - 0.05, belt - 0.02, xb, y + 0.05, roof)
        if roof_rails:
            xa, xb = sorted((s * (gw - 0.12), s * (gw - 0.06)))
            p.box("Metall", xa, y_a2 + 0.15, roof + 0.07, xb, y_c2 - 0.1, roof + 0.12)
            for y in (y_a2 + 0.2, y_c2 - 0.15):
                p.box("Metall", xa, y - 0.03, roof + 0.05, xb, y + 0.03, roof + 0.12)


def _mirrors(p, half_w, y, z):
    for s in (-1, 1):
        xa, xb = sorted((s * (half_w - 0.02), s * (half_w + 0.14)))
        p.box("Lack", xa, y, z, xb, y + 0.10, z + 0.12)
        xa, xb = sorted((s * (half_w + 0.02), s * (half_w + 0.13)))
        p.box("Glas", xa, y + 0.10, z + 0.015, xb, y + 0.105, z + 0.105)


def make_car(name, length, width, zb, wheel_r, wheel_y, top, glass, light_z, b_pillars=(), roof_rails=False):
    p = Piece(name)
    half_w = width / 2
    p.prism("Lack", _body_profile(length, zb, [(-wheel_y, wheel_r + 0.06), (wheel_y, wheel_r + 0.06)], top),
            "x", -half_w, half_w)
    y_a, y_a2, y_c2, y_c, belt, roof = glass
    _greenhouse(p, half_w, y_a, y_a2, y_c2, y_c, belt, roof, b_pillars, roof_rails)
    _wheels(p, half_w, (-wheel_y, wheel_y), wheel_r)
    _lights(p, length, half_w, light_z)
    _bumpers(p, length, half_w, zb + 0.04, zb + 0.16)
    half = length / 2
    p.box("Reifen", -(half_w - 0.48), -half - 0.02, light_z - 0.09, half_w - 0.48, -half + 0.05, light_z + 0.04)  # Grill
    p.box("Rahmen", -0.25, half - 0.02, zb + 0.20, 0.25, half + 0.025, zb + 0.31)                               # Kennzeichen
    p.box("Rahmen", -0.25, -half - 0.08, zb + 0.06, 0.25, -half - 0.065, zb + 0.15)
    _mirrors(p, half_w, y_a + 0.12, belt + 0.02)
    for s in (-1, 1):                                                                        # Türgriffe
        xa, xb = sorted((s * (half_w - 0.005), s * (half_w + 0.015)))
        for y in [y_a + 0.55] + [b + 0.45 for b in b_pillars]:
            p.box("Metall", xa, y, belt - 0.12, xb, y + 0.14, belt - 0.09)
    # dunkler Unterboden zwischen den Rädern
    p.box("Reifen", -(half_w - 0.12), -wheel_y, 0.16, half_w - 0.12, wheel_y, zb + 0.02)
    return p.build(bevel=0.012)


def make_van(name):
    """Kastenwagen: kurze Haube, steile Scheibe, hoher Laderaum mit Streifen in der Zweitfarbe."""
    length, width, zb, r, wy, light_z = 5.2, 1.96, 0.30, 0.34, 1.75, 0.72
    half, half_w = length / 2, width / 2
    p = Piece(name)
    top = [(2.60, 0.40), (2.62, 0.50), (2.60, 2.12), (2.50, 2.22), (-1.30, 2.22), (-1.48, 2.14), (-2.04, 1.20),
           (-2.50, 1.02), (-2.62, 0.80), (-2.62, 0.46), (-2.58, 0.38)]
    p.prism("Lack", _body_profile(length, zb, [(-wy, r + 0.07), (wy, r + 0.07)], top), "x", -half_w, half_w)
    p.box("Dach", -(half_w - 0.04), -1.32, 2.215, half_w - 0.04, 2.48, 2.245)            # Dach (Schnee)
    # Windschutzscheibe (knapp vor der Karosserie)
    p.prism("Glas", [(-2.07, 1.24), (-1.52, 2.10), (-1.47, 2.08), (-2.02, 1.21)], "x", -(half_w - 0.1), half_w - 0.1)
    for s in (-1, 1):
        xa, xb = sorted((s * (half_w - 0.005), s * (half_w + 0.012)))
        p.box("Glas", xa, -1.62, 1.28, xb, -1.02, 1.92)                     # Seitenfenster Fahrerhaus
        p.box("Akzent", xa, -0.80, 1.00, xb, 2.52, 1.28)                     # Streifen
        p.box("Akzent", xa, -0.80, 1.40, xb, 2.52, 1.48)
        p.box("Reifen", xa, -0.95, 0.42, xb, -0.92, 2.05)                   # Fuge Fahrertür / Laderaum
    p.box("Reifen", -0.01, half - 0.01, 0.48, 0.01, half + 0.02, 2.06)      # Fuge der Hecktüren
    for s in (-1, 1):
        xa, xb = sorted((s * 0.08, s * 0.16))
        p.box("Metall", xa, half, 1.10, xb, half + 0.04, 1.16)             # Griffe hinten
    _wheels(p, half_w, (-wy, wy), r, tyre_w=0.24)
    _lights(p, length, half_w, light_z, rear_wide=0.22)
    _bumpers(p, length, half_w, zb + 0.06, zb + 0.20)
    p.box("Reifen", -(half_w - 0.5), -half - 0.02, light_z - 0.10, half_w - 0.5, -half + 0.05, light_z + 0.05)
    _mirrors(p, half_w, -1.9, 1.35)
    p.box("Reifen", -(half_w - 0.12), -wy, 0.18, half_w - 0.12, wy, zb + 0.02)
    return p.build(bevel=0.015)


def make_bus(name):
    """Stadtbus: Fensterband mit Säulen, zwei Türen rechts, Zielanzeige, Klimaanlage auf dem Dach."""
    length, width, zb, r, light_z = 10.0, 2.45, 0.36, 0.50, 0.85
    half, half_w = length / 2, width / 2
    wf, wr = -3.25, 2.75
    p = Piece(name)
    top = [(5.0, 0.46), (5.03, 0.62), (5.0, 2.82), (4.88, 2.96), (-4.84, 2.96), (-4.98, 2.84), (-5.04, 0.62),
           (-5.0, 0.46)]
    p.prism("Lack", _body_profile(length, zb, [(wf, r + 0.08), (wr, r + 0.08)], top), "x", -half_w, half_w)
    p.box("Dach", -(half_w - 0.05), -4.80, 2.955, half_w - 0.05, 4.85, 2.985)            # Dach (Schnee)
    # Fensterband und Säulen auf beiden Seiten
    for s in (-1, 1):
        xa, xb = sorted((s * (half_w - 0.005), s * (half_w + 0.012)))
        p.box("Glas", xa, -4.35, 1.28, xb, 4.55, 2.48)
        xa2, xb2 = sorted((s * (half_w + 0.012), s * (half_w + 0.03)))
        y = -4.35
        while y <= 4.56:
            p.box("Lack", xa2, y - 0.07, 1.26, xb2, y + 0.07, 2.50)
            y += 1.27
        p.box("Akzent", xa, -4.9, 0.95, xb, 4.9, 1.12)                       # Zierstreifen
    # Türen rechts (Fahrerrichtung -Y: rechts = -X): Glas bis unten, Rahmen
    for (y0, y1) in ((-4.55, -3.75), (0.15, 1.25)):
        x0, x1 = -(half_w + 0.03), -(half_w - 0.005)
        p.box("Glas", x0, y0, 0.48, x1, y1, 2.50)
        p.box("Metall", x0 - 0.005, (y0 + y1) / 2 - 0.02, 0.48, x1, (y0 + y1) / 2 + 0.02, 2.50)
        p.box("Metall", x0 - 0.005, y0, 2.48, x1, y1, 2.55)
    # Front: große Scheibe, Zielanzeige, Scheibenwischer; Heck: Fenster
    p.box("Glas", -(half_w - 0.10), -5.03, 1.10, half_w - 0.10, -4.99, 2.50)
    p.box("Schild", -0.85, -5.04, 2.56, 0.85, -5.0, 2.82)
    p.box("Reifen", -(half_w - 0.08), -5.045, 2.52, half_w - 0.08, -5.0, 2.86)
    for xw in (-0.45, 0.45):
        p.rod("Reifen", (xw, -5.05, 1.14), (xw + 0.35, -5.05, 1.6), 0.015, segments=4, smooth=False)
    p.box("Glas", -0.95, 4.99, 1.65, 0.95, 5.03, 2.55)
    p.box("Metall", -0.7, 0.4, 2.96, 0.7, 2.4, 3.22)                         # Klimaanlage
    p.box("Metall", -0.55, 0.55, 3.22, 0.55, 2.25, 3.26)
    _wheels(p, half_w, (wf, wr), r, tyre_w=0.3)
    _lights(p, length, half_w, light_z, front_wide=0.34, rear_wide=0.26)
    _bumpers(p, length, half_w, zb + 0.06, zb + 0.24, depth=0.14)
    p.box("Reifen", -(half_w - 0.55), -5.02, light_z - 0.12, half_w - 0.55, -4.95, light_z + 0.08)
    for s in (-1, 1):                                                         # Spiegel an Armen
        x0 = s * (half_w - 0.02)
        x1 = s * (half_w + 0.30)
        p.rod("Reifen", (x0, -4.9, 2.4), (x1, -5.1, 2.3), 0.025, segments=4, smooth=False)
        xa, xb = sorted((x1 - s * 0.05, x1 + s * 0.05))
        p.box("Reifen", xa, -5.16, 1.95, xb, -5.06, 2.32)
    p.box("Reifen", -(half_w - 0.14), wf, 0.22, half_w - 0.14, wr, zb + 0.02)
    return p.build(bevel=0.02)


make_car("car_small", 3.7, 1.66, 0.25, 0.29, 1.18,
         [(1.85, 0.34), (1.88, 0.48), (1.86, 0.86), (1.72, 0.90), (-0.55, 0.88), (-1.10, 0.80), (-1.76, 0.72),
          (-1.87, 0.60), (-1.88, 0.42), (-1.84, 0.33)],
         (-0.55, -0.05, 1.38, 1.76, 0.88, 1.42), 0.62, b_pillars=(0.55,))
make_car("car_sedan", 4.4, 1.76, 0.26, 0.31, 1.38,
         [(2.20, 0.36), (2.24, 0.48), (2.22, 0.76), (2.08, 0.86), (1.60, 0.88), (-0.78, 0.88), (-1.30, 0.82),
          (-2.08, 0.75), (-2.22, 0.64), (-2.24, 0.44), (-2.20, 0.34)],
         (-0.78, -0.15, 0.95, 1.58, 0.88, 1.40), 0.64, b_pillars=(0.35,))
make_car("car_wagon", 4.4, 1.78, 0.27, 0.31, 1.40,
         [(2.20, 0.37), (2.24, 0.48), (2.23, 0.86), (2.10, 0.90), (-0.78, 0.90), (-1.30, 0.83),
          (-2.08, 0.76), (-2.22, 0.64), (-2.24, 0.44), (-2.20, 0.35)],
         (-0.78, -0.15, 2.00, 2.14, 0.90, 1.44), 0.64, b_pillars=(0.35, 1.30), roof_rails=True)
make_van("van_delivery")
make_bus("bus_city")
