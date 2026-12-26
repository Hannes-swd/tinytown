# TinyTown – Fahrzeuge als Detail-Miniaturen (19 Modelle).
#
# Wird von make_kit.py nach vehicle_shapes.py mit exec() geladen (Hüllen, Räder und Anbauteile stehen dort).
# Maße in Metern. Blender: X quer, Z oben, VORNE = -Y (im Spiel +Z). Ursprung = Mitte unten.
#
# Rollen (Farben aus den Fahrzeug-Paletten in src/city/HouseStyle.cpp):
#   Lack = Wagenfarbe (glänzend, ohne Schnee), Schornstein = Dachlack (Dachfarbe, ohne Schnee),
#   Dach = Schneeauflage auf dem Dach, Akzent = Zweitfarbe (Streifen, Zierfeld, Räumschild),
#   Kasten = Aufbau bei Lkw/RTW, Laden = Rollläden (Feuerwehr), Glas = Scheiben, Metall = Chrom,
#   Rahmen = Felgen, Reifen = Gummi/Kunststoff, Leuchte = Scheinwerfer, Ruecklicht = Rücklichter,
#   Wand = Kennzeichen/Weißwand, Tuer = Blaulicht (aus, blaues Glas), Schild = Leuchtschild (Taxi, Bus, Rundumleuchte).
#
# Länge, Breite und Scheinwerferhöhe jedes Modells stehen auch in src/game/VehicleCatalog.cpp
# (Abstände, Lichtkegel) – beide Stellen zusammen ändern. Die Ausgabe "TT_VEHICLE ..." listet sie.


# ===========================================================================
# Pkw
# ===========================================================================
def _car_front(p, sh, light_z, lamps, grille, trim, bumper="Reifen"):
    """Front: Scheinwerfer (folgen der Rundung um die Ecke), Grill, Stoßfänger mit Lufteinlass, Kennzeichen."""
    fy, hw, zb = sh.front_y, sh.hw, sh.zb
    x_out = hw - 0.035
    if lamps == "round":
        for s in (-1, 1):
            x = s * (hw - 0.25)
            y = fy(x, light_z) + 0.02
            _round_lamp(p, "Leuchte", x, y, light_z, 0.115)
            _fpatch(p, "Akzent", fy, -1, s * (hw - 0.16), s * (hw - 0.05), light_z - 0.17, light_z - 0.12, out=0.008, nx=3, nz=1)
        x_in = hw - 0.42
    elif lamps == "slim":
        for s in (-1, 1):
            a, b = s * (hw - 0.50), s * x_out
            _fpatch(p, "Reifen", fy, -1, a, b, lambda t: light_z - 0.045 + 0.02 * t, lambda t: light_z + 0.02 + 0.055 * t, out=0.004, nx=8)
            _fpatch(p, "Leuchte", fy, -1, s * (hw - 0.46), s * (hw - 0.09), lambda t: light_z - 0.022 + 0.02 * t,
                    lambda t: light_z + 0.006 + 0.04 * t, out=0.012, nx=7, nz=1)
        x_in = hw - 0.56
    else:
        for s in (-1, 1):
            a, b = s * (hw - 0.47), s * x_out
            _fpatch(p, "Reifen", fy, -1, a, b, lambda t: light_z - 0.075 + 0.03 * t, lambda t: light_z + 0.06 + 0.035 * t, out=0.004, nx=8)
            for (u0, u1) in ((0.43, 0.30), (0.27, 0.15)):               # zwei Linsen
                _fpatch(p, "Leuchte", fy, -1, s * (hw - u0), s * (hw - u1), light_z - 0.040, light_z + 0.045, out=0.012, nx=3, nz=1)
            _fpatch(p, "Leuchte", fy, -1, s * (hw - 0.45), s * (hw - 0.06), lambda t: light_z - 0.068 + 0.03 * t,
                    lambda t: light_z - 0.052 + 0.03 * t, out=0.012, nx=6, nz=1)          # Tagfahrlicht
        x_in = hw - 0.52
    gz0, gz1 = light_z - 0.085, light_z + 0.055
    if grille == "chrome":
        gx = min(x_in, 0.36)
        gz0, gz1 = light_z - 0.20, light_z + 0.09
        _fpatch(p, "Metall", fy, -1, -gx, gx, gz0, gz1, out=0.018, nx=6, nz=2)
        _fpatch(p, "Reifen", fy, -1, -gx + 0.03, gx - 0.03, gz0 + 0.03, gz1 - 0.03, out=0.024, nx=6, nz=2)
        for k in range(11):
            x = (-gx + 0.055) + k * (2 * gx - 0.11) / 10
            _fpatch(p, "Metall", fy, -1, x - 0.008, x + 0.008, gz0 + 0.03, gz1 - 0.03, out=0.034, nx=1, nz=2)
        p.ball("Metall", 0.0, fy(0, gz1) + 0.05, gz1 + 0.05, 0.03, subdiv=2, sy=1.6, sz=0.8)
    elif grille == "slim":
        _fpatch(p, "Reifen", fy, -1, -x_in, x_in, light_z - 0.02, light_z + 0.012, out=0.004, nx=8, nz=1)
    else:
        _fpatch(p, "Metall" if trim == "Metall" else "Reifen", fy, -1, -x_in, x_in, gz0, gz1, out=0.006, nx=8)
        _fpatch(p, "Reifen", fy, -1, -x_in + 0.015, x_in - 0.015, gz0 + 0.012, gz1 - 0.012, out=0.010, nx=8)
        for k in range(4):
            z = gz0 + 0.03 + k * (gz1 - gz0 - 0.06) / 3
            _fpatch(p, "Metall", fy, -1, -x_in + 0.025, x_in - 0.025, z - 0.004, z + 0.004, out=0.016, nx=8, nz=1)
    if grille != "chrome":
        y = fy(0, light_z)
        p.rod("Metall", (0, y + 0.01, light_z - 0.015), (0, y - 0.024, light_z - 0.015), 0.042, 0.036, segments=16, smooth=False)
    # Stoßfänger: untere Blende, breiter Lufteinlass, Nebelleuchten in dunklen Taschen
    z0 = zb + 0.05
    _fpatch(p, bumper, fy, -1, -hw + 0.07, hw - 0.07, z0, z0 + 0.045, out=0.016, nx=12, nz=1)
    _fpatch(p, "Reifen", fy, -1, -hw * 0.50, hw * 0.50, z0 + 0.055, z0 + 0.155, out=0.004, nx=8, nz=1)
    for z in (z0 + 0.085, z0 + 0.120):
        _fpatch(p, bumper, fy, -1, -hw * 0.48, hw * 0.48, z, z + 0.008, out=0.010, nx=8, nz=1)
    for s in (-1, 1):
        _fpatch(p, "Reifen", fy, -1, s * (hw - 0.30), s * (hw - 0.07), lambda t: z0 + 0.06 + 0.03 * t, z0 + 0.155, out=0.004, nx=5, nz=1)
        x = s * (hw - 0.235)
        y = fy(x, z0 + 0.11)
        p.rod("Leuchte", (x, y + 0.02, z0 + 0.11), (x, y - 0.012, z0 + 0.11), 0.032, segments=12, smooth=False)
    _plate(p, fy(0.2, z0 + 0.19) - 0.012, z0 + 0.19, front=True)


def _car_rear(p, sh, tail_z, lamps, bumper="Reifen", exhaust=1, lid=None):
    """Heck: Rücklichter um die Ecke gezogen, Klappe mit Griffmulde und Kennzeichen, Diffusor, Auspuff."""
    fy, hw, zb = sh.rear_y, sh.hw, sh.zb
    if lamps == "round":
        for s in (-1, 1):
            for (z, r_, ro) in ((tail_z + 0.05, 0.062, "Ruecklicht"), (tail_z - 0.085, 0.045, "Wand")):
                x = s * (hw - 0.17)
                _round_lamp(p, ro, x, fy(x, z) - 0.01, z, r_, front=False)
    elif lamps == "tall":
        for s in (-1, 1):
            _fpatch(p, "Reifen", fy, 1, s * (hw - 0.20), s * (hw - 0.04), tail_z - 0.16, tail_z + 0.17, out=0.004, nx=5, nz=3)
            _fpatch(p, "Ruecklicht", fy, 1, s * (hw - 0.185), s * (hw - 0.055), tail_z - 0.02, tail_z + 0.155, out=0.014, nx=4, nz=2)
            _fpatch(p, "Wand", fy, 1, s * (hw - 0.185), s * (hw - 0.055), tail_z - 0.075, tail_z - 0.03, out=0.012, nx=4, nz=1)
            _fpatch(p, "Ruecklicht", fy, 1, s * (hw - 0.185), s * (hw - 0.055), tail_z - 0.145, tail_z - 0.085, out=0.012, nx=4, nz=1)
    else:
        h = 0.045 if lamps == "slim" else 0.07
        for s in (-1, 1):
            a, b = s * (hw - 0.44), s * (hw - 0.035)
            _fpatch(p, "Reifen", fy, 1, a, b, lambda t: tail_z - h * 0.7 - 0.02 * t, tail_z + h, out=0.004, nx=8)
            _fpatch(p, "Ruecklicht", fy, 1, s * (hw - 0.425), s * (hw - 0.05), tail_z + 0.004, tail_z + h - 0.012, out=0.014, nx=7, nz=1)
            _fpatch(p, "Ruecklicht", fy, 1, s * (hw - 0.27), s * (hw - 0.05), lambda t: tail_z - h * 0.7 + 0.012 - 0.018 * t, tail_z - 0.006, out=0.012, nx=5, nz=1)
            _fpatch(p, "Wand", fy, 1, s * (hw - 0.42), s * (hw - 0.285), tail_z - h * 0.7 + 0.012, tail_z - 0.006, out=0.012, nx=3, nz=1)
        if lamps == "slim":
            _fpatch(p, "Ruecklicht", fy, 1, -hw + 0.44, hw - 0.44, tail_z + 0.008, tail_z + 0.024, out=0.008, nx=6, nz=1)
    # Kofferklappe: Fuge unter den Leuchten, Mulde mit Kennzeichen
    zp = tail_z - 0.17 if lid is None else lid
    _fpatch(p, "Reifen", fy, 1, -hw + 0.30, hw - 0.30, zp - 0.085, zp - 0.077, out=0.003, nx=8, nz=1)
    _plate(p, fy(0.2, zp) + 0.012, zp, front=False)
    p.rod("Metall", (0, fy(0, tail_z + 0.03) - 0.01, tail_z + 0.02), (0, fy(0, tail_z + 0.03) + 0.02, tail_z + 0.02), 0.036, 0.03, segments=16, smooth=False)
    # Stoßfänger, Rückstrahler, Diffusor mit Finnen, Auspuff
    z0 = zb + 0.05
    _fpatch(p, bumper, fy, 1, -hw + 0.07, hw - 0.07, z0, z0 + 0.075, out=0.016, nx=12, nz=1)
    for s in (-1, 1):
        _fpatch(p, "Ruecklicht", fy, 1, s * (hw - 0.30), s * (hw - 0.14), z0 + 0.10, z0 + 0.125, out=0.010, nx=3, nz=1)
    y = sh.half
    for k in range(5):
        x = -0.30 + k * 0.15
        p.box("Reifen", x - 0.008, y - 0.12, zb - 0.02, x + 0.008, y + 0.018, z0 + 0.06)
    for s in ((-1,) if exhaust == 1 else (-1, 1)):
        x = s * (hw - 0.36)
        p.rod("Metall", (x, y - 0.25, z0 + 0.012), (x, y + 0.035, z0 + 0.012), 0.040, segments=14)
        p.rod("Reifen", (x, y + 0.02, z0 + 0.012), (x, y + 0.037, z0 + 0.012), 0.031, segments=14, smooth=False)


def make_car(name, length, width, zb, r, wf, wr, top, glass, light_z, tail_z, pillars=(), windows=None, rails=False, wheel="alloy",
             grille="mesh", lamps="rect", rear_lamps=None, trim="Reifen", cladding=False, wheel_w=0.22, extras=None, antenna=True,
             doors=None, exhaust=1, hatch=False, handles=None, lid=None, **shape):
    p = Piece(name)
    sh = _Shell(length, width, zb, r, wf, wr, top, glass, pillars=pillars, windows=windows, **shape)
    sh.build(p, trim=trim)
    hw, half = sh.hw, sh.half
    y_a, y_a2, y_c2, y_c, belt, roof = glass
    hf = sh.hw_fn
    # --- Fugen, Griffe, Zierleisten -------------------------------------------------------
    doors = doors or ([y_a + 0.16] + list(pillars) + [min(y_c - 0.10, wr - r - 0.10)])
    zs = zb + 0.11
    for y in doors:
        _seam(p, hf, y, zs, belt - 0.02)
    _hseam(p, hf, zs, doors[0], doors[-1], n=14)
    sh.hood_lines(p, y_a - 0.10, -half + 0.34, sh.gw0 - 0.02, hw - 0.34)
    hx = hw - 0.34
    pts = [(x, -half + 0.34, sh.top_z(x, -half + 0.34) - 0.001) for x in [hx * (k / 4 - 1) for k in range(9)]]
    p.tube("Reifen", pts, [0.005] * 9, sides=4, smooth=False, tip=False)
    for y in (handles or [b - 0.24 for b in doors[1:]]):
        _handle(p, hf, y, belt - 0.115, "Metall" if trim == "Metall" else "Lack")
    if trim == "Metall":
        _hseam(p, hf, zb + 0.24, wf + r + 0.12, wr - r - 0.12, rad=0.011, role_name="Metall")
    if not hatch and y_c < half - 0.35:                                                # Kofferdeckel
        yl = y_c + 0.06
        xl = hw - 0.24
        for s in (-1, 1):
            q = [(s * xl, yl + (half - 0.10 - yl) * k / 6, sh.top_z(xl, yl + (half - 0.10 - yl) * k / 6) - 0.001) for k in range(7)]
            p.tube("Reifen", q, [0.005] * 7, sides=4, smooth=False, tip=False)
    ym = y_a + 0.20
    _mirrors(p, sh.gwf(belt + 0.05, ym), ym, belt + 0.05)
    sh.wipers(p)
    if rails:                                                                         # Dachreling auf Füßen
        for s in (-1, 1):
            ys = [y_a2 + 0.22 + (y_c2 - 0.16 - y_a2 - 0.22) * k / 8 for k in range(9)]
            xr = lambda y: sh.gwf(roof, y) - 0.055
            q = [(s * xr(y), y, sh.top_z(xr(y), y) + (0.055 if 0 < k < 8 else 0.0)) for k, y in enumerate(ys)]
            p.tube("Metall", q, [0.016] * 9, sides=6, tip=False)
            for k in (3, 5):
                x, y, z = q[k]
                p.box("Metall", x - 0.014, y - 0.03, z - 0.06, x + 0.014, y + 0.03, z)
    if antenna:
        y = y_c2 - 0.24
        z = sh.top_z(0, y)
        p.prism("Lack", [(y - 0.02, z - 0.02), (y + 0.17, z - 0.02), (y + 0.16, z + 0.075), (y + 0.11, z + 0.07)], "x", -0.018, 0.018)
    # --- Front, Heck ------------------------------------------------------------------------
    _car_front(p, sh, light_z, lamps, grille, trim, bumper="Metall" if trim == "Metall" else "Reifen")
    _car_rear(p, sh, tail_z, rear_lamps or lamps, bumper="Metall" if trim == "Metall" else "Reifen", exhaust=exhaust, lid=lid)
    # --- Räder und Unterboden ----------------------------------------------------------------
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb)
    p.box("Reifen", -(hw - 0.16), -half + 0.30, zb - 0.07, hw - 0.16, half - 0.30, zb + 0.03)
    _band(p, "Reifen" if cladding else "Lack", hf, wf + r + 0.12, wr - r - 0.12, zb + 0.005, zb + (0.17 if cladding else 0.065), out=0.016)
    if cladding:                                                                      # Radlauf-Verkleidung
        for y in (wf, wr):
            for s in (-1, 1):
                rows = []
                for rad, o in ((r + 0.067, 0.004), (r + 0.075, 0.022), (r + 0.125, 0.020), (r + 0.135, 0.002)):
                    row = []
                    for k in range(17):
                        a = math.pi * k / 16
                        yy, zz = y + rad * math.cos(a), zb + 0.02 + rad * math.sin(a) * 0.95
                        row.append((s * (hf(yy, zz) + o), yy, zz))
                    rows.append(row)
                p.sheet("Reifen", rows, up_hint=Vector((s, 0, 0.01)))
    _axle(p, hw, wf, r, wheel_w, wheel, inset=0.035)
    _axle(p, hw, wr, r, wheel_w, wheel, inset=0.035)
    if extras:
        extras(p, sh)
    sh.door_info(name, doors[0], doors[1])
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.006)


# --- Sonderteile ----------------------------------------------------------------------
def _taxi_extras(p, sh):
    """Taxischild auf dem Dach (leuchtet) mit Sockel und Schriftfeld."""
    y = 0.5 * (sh.y_a2 + sh.y_c2) - 0.1
    z = sh.top_z(0, y) - 0.005
    p.box("Reifen", -0.30, y - 0.075, z, 0.30, y + 0.075, z + 0.035)
    p.prism("Schild", [(y - 0.085, z + 0.035), (y + 0.085, z + 0.035), (y + 0.045, z + 0.18), (y - 0.045, z + 0.18)], "x", -0.27, 0.27)
    for d in (-1, 1):                                      # Buchstaben T A X I auf beiden Seiten
        for k, bars in enumerate((((0, 0.5, 1, 0.5), (0.5, -0.5, 0.5, 0.5)),
                                  ((0, -0.5, 0.5, 0.5), (0.5, 0.5, 1, -0.5), (0.25, -0.1, 0.75, -0.1)),
                                  ((0, -0.5, 1, 0.5), (0, 0.5, 1, -0.5)), ((0.5, -0.5, 0.5, 0.5),))):
            for (a, b, c, e) in bars:
                def at(u, v):
                    x = (-0.19 + k * 0.105 + u * 0.065) * -d
                    zz = z + 0.105 + v * 0.075
                    return (x, y + d * (0.085 - 0.04 * (zz - z - 0.035) / 0.145 + 0.002), zz)
                p.rod("Reifen", at(a, b), at(c, e), 0.0085, segments=4, smooth=False)


def _police_extras(p, sh):
    y = sh.y_a2 + 0.40
    _lightbar(p, y, sh.top_z(0.3, y) + 0.02, 0.56, length=0.27)
    hf, zb = sh.hw_fn, sh.zb
    top = sh.belt - 0.17

    def lo(y_):
        z = zb + 0.24
        for w in (sh.wf, sh.wr):
            d = abs(y_ - w) / (sh.r + 0.12)
            if d < 1:
                z = max(z, zb + (sh.r + 0.12) * math.sqrt(1 - d * d))
        return min(z, top)
    _band(p, "Akzent", hf, -sh.half + 0.42, sh.half - 0.34, lo, top, n=44, out=0.0035)     # breiter Streifen
    _band(p, "Wand", hf, -sh.half + 0.42, sh.half - 0.34, top + 0.012, top + 0.034, n=30, out=0.0035, nz=1)
    # Streifen über die Haube
    for s in (-1, 1):
        rows = []
        for k in range(9):
            yy = -sh.half + 0.42 + (sh.y_a - 0.16 + sh.half - 0.42) * k / 8
            rows.append([(s * x, yy, sh.top_z(x, yy) + 0.003) for x in (0.16, 0.26, 0.36)])
        p.sheet("Akzent", rows)
    y = sh.y_c2 - 0.40
    p.cyl("Reifen", sh.top_z(0.25, y) - 0.03, sh.top_z(0.25, y) + 0.05, 0.035, 0.022, segments=10, x=0.25, y=y)
    p.rod("Reifen", (0.25, y, sh.top_z(0.25, y)), (0.25, y + 0.10, sh.top_z(0.25, y) + 0.50), 0.013, 0.007, segments=5)


def _sport_extras(p, sh):
    """Heckflügel auf Stützen, seitliche Lufteinlässe, Frontlippe."""
    hw = sh.hw
    y = sh.half - 0.24
    z = sh.top_z(0, y)
    p.prism("Lack", [(y - 0.13, z + 0.150), (y + 0.02, z + 0.172), (y + 0.17, z + 0.200), (y + 0.17, z + 0.188), (y + 0.0, z + 0.150),
                     (y - 0.12, z + 0.138)], "x", -hw + 0.16, hw - 0.16)
    for s in (-1, 1):
        p.prism("Reifen", [(y - 0.06, z - 0.03), (y + 0.09, z - 0.03), (y + 0.12, z + 0.165), (y - 0.02, z + 0.155)], "x", s * 0.46 - 0.012, s * 0.46 + 0.012)
        a, b = sorted((s * (hw - 0.18), s * (hw - 0.16)))
        p.prism("Lack", [(y - 0.14, z + 0.10), (y + 0.18, z + 0.13), (y + 0.19, z + 0.225), (y - 0.13, z + 0.165)], "x", a, b)
    y0 = sh.wr - sh.r - 0.52
    _band(p, "Reifen", sh.hw_fn, y0, y0 + 0.34, lambda q: sh.zb + 0.22, lambda q: sh.zb + 0.24 + 0.26 * (q - y0) / 0.34, n=6, out=0.004)
    for k in range(3):
        yy = y0 + 0.14 + k * 0.08
        _band(p, "Lack", sh.hw_fn, yy, yy + 0.016, sh.zb + 0.22, sh.zb + 0.24 + 0.26 * (yy - y0) / 0.34, n=1, out=0.012)
    _fpatch(p, "Reifen", sh.front_y, -1, -hw + 0.12, hw - 0.12, sh.zb + 0.035, sh.zb + 0.055, out=0.05, nx=12, nz=1)


# ===========================================================================
# Pick-up (Doppelkabine, offene Ladefläche)
# ===========================================================================
def make_pickup(name):
    length, width, zb, r, light_z = 5.40, 1.95, 0.46, 0.41, 0.88
    wf, wr = -1.72, 1.62
    bed0, rim, floor = 0.56, 1.20, 0.80
    glass = (-1.32, -0.66, 0.36, 0.50, 1.20, 1.80)
    top = [(-2.70, 1.08), (-2.45, 1.13), (-1.32, 1.20), (0.50, 1.20), (2.70, 1.20)]
    p = Piece(name)
    sh = _Shell(length, width, zb, r, wf, wr, top, glass, pillars=(-0.30,), windows=(-1.32, 0.31), tumble=0.13, rx=0.26, ry=0.20,
                rear_glass=True, crown=0.055, flare=0.035, open_bed=(bed0, 2.62), bow=0.06, end_round=0.06, lean=0.06, c_frame=0.10)
    sh.build(p)
    hw, half, hf = sh.hw, sh.half, sh.hw_fn
    # Ladefläche: Boden mit Rippen, Innenwände, Radkästen, Rolle/Spanngurt, Kisten
    xi = hw - 0.17
    y1 = 2.60
    p.box("Reifen", -xi - 0.02, bed0 - 0.02, floor - 0.04, xi + 0.02, y1, floor)
    for k in range(9):
        x = -xi + 0.08 + k * (2 * xi - 0.16) / 8
        p.box("Reifen", x - 0.03, bed0, floor, x + 0.03, y1 - 0.02, floor + 0.015)
    for s in (-1, 1):
        a, b = sorted((s * xi, s * (xi + 0.04)))
        p.box("Reifen", a, bed0 - 0.02, floor - 0.04, b, y1, rim - 0.012)
        p.box("Reifen", *(sorted((s * (xi - 0.18), s * xi))[0], wr - 0.42, floor), sorted((s * (xi - 0.18), s * xi))[1], wr + 0.42, floor + 0.17)
        p.tube("Reifen", [(s * (hw - 0.115), bed0 + 0.03, rim + 0.005), (s * (hw - 0.115), y1 - 0.02, rim + 0.005)], [0.035, 0.035], sides=6, tip=False)
    p.box("Reifen", -xi - 0.04, bed0 - 0.05, floor - 0.04, xi + 0.04, bed0 + 0.01, rim)
    p.box("Reifen", -xi - 0.04, y1 - 0.02, floor - 0.04, xi + 0.04, y1 + 0.02, rim - 0.004)
    p.tube("Metall", [(-hw + 0.17, bed0 + 0.12, rim), (-hw + 0.20, bed0 + 0.10, 1.72), (-hw + 0.30, bed0 + 0.09, 1.79),
                      (hw - 0.30, bed0 + 0.09, 1.79), (hw - 0.20, bed0 + 0.10, 1.72), (hw - 0.17, bed0 + 0.12, rim)], [0.032] * 6, sides=8, tip=False)
    # Fugen, Griffe
    for y in (-1.16, -0.30, 0.44, bed0 + 0.02):
        _seam(p, hf, y, zb + 0.12, 1.17)
    _hseam(p, hf, zb + 0.12, -1.16, 0.44)
    for y in (-0.54, 0.20):
        _handle(p, hf, y, 1.075, "Reifen")
    sh.hood_lines(p, -1.42, -2.44, sh.gw0 - 0.02, hw - 0.30)
    _mirrors(p, sh.gwf(1.27, -1.10), -1.12, 1.29, "Reifen", big=False)
    sh.wipers(p)
    # Front: hoher Grill mit Chromstegen, Scheinwerfer, Stoßstange mit Unterfahrschutz
    fy, ry = sh.front_y, sh.rear_y
    for s in (-1, 1):
        _fpatch(p, "Reifen", fy, -1, s * (hw - 0.43), s * (hw - 0.04), light_z - 0.10, light_z + 0.09, out=0.004, nx=7)
        for (u0, u1) in ((0.40, 0.26), (0.23, 0.12)):
            _fpatch(p, "Leuchte", fy, -1, s * (hw - u0), s * (hw - u1), light_z - 0.05, light_z + 0.065, out=0.014, nx=3, nz=1)
        _fpatch(p, "Akzent", fy, -1, s * (hw - 0.40), s * (hw - 0.07), light_z - 0.085, light_z - 0.062, out=0.012, nx=5, nz=1)
    _fpatch(p, "Metall", fy, -1, -0.50, 0.50, light_z - 0.17, light_z + 0.13, out=0.016, nx=6)
    _fpatch(p, "Reifen", fy, -1, -0.465, 0.465, light_z - 0.14, light_z + 0.10, out=0.022, nx=6)
    for z in (light_z - 0.085, light_z - 0.02, light_z + 0.045):
        _fpatch(p, "Metall", fy, -1, -0.465, 0.465, z - 0.012, z + 0.012, out=0.034, nx=6, nz=1)
    _fpatch(p, "Metall", fy, -1, -hw + 0.02, hw - 0.02, zb + 0.06, zb + 0.20, out=0.055, nx=14, nz=2)
    _fpatch(p, "Reifen", fy, -1, -0.42, 0.42, zb + 0.075, zb + 0.105, out=0.062, nx=6, nz=1)
    _plate(p, fy(0.2, zb + 0.15) - 0.06, zb + 0.155, front=True, h=0.045)
    for s in (-1, 1):
        x = s * (hw - 0.26)
        p.rod("Leuchte", (x, fy(x, zb + 0.13) - 0.02, zb + 0.13), (x, fy(x, zb + 0.13) - 0.066, zb + 0.13), 0.04, segments=12, smooth=False)
        x = s * 0.30
        p.tube("Metall", [(x, -half + 0.05, zb + 0.02), (x, -half - 0.045, zb + 0.0), (x, -half - 0.05, zb + 0.06)], [0.018] * 3, sides=6, tip=False)
    # Heck: hohe Leuchten, Klappe mit Griff, Trittstufe, Kupplung
    for s in (-1, 1):
        _fpatch(p, "Reifen", ry, 1, s * (hw - 0.17), s * (hw - 0.035), rim - 0.40, rim - 0.09, out=0.004, nx=4)
        _fpatch(p, "Ruecklicht", ry, 1, s * (hw - 0.155), s * (hw - 0.05), rim - 0.24, rim - 0.105, out=0.014, nx=3, nz=1)
        _fpatch(p, "Wand", ry, 1, s * (hw - 0.155), s * (hw - 0.05), rim - 0.295, rim - 0.25, out=0.012, nx=3, nz=1)
        _fpatch(p, "Ruecklicht", ry, 1, s * (hw - 0.155), s * (hw - 0.05), rim - 0.385, rim - 0.305, out=0.012, nx=3, nz=1)
        _fpatch(p, "Reifen", ry, 1, s * (hw - 0.205), s * (hw - 0.197), zb + 0.24, rim - 0.07, out=0.003, nx=1, nz=1)
    _fpatch(p, "Reifen", ry, 1, -0.17, 0.17, rim - 0.17, rim - 0.09, out=0.004, nx=2, nz=1)
    _fpatch(p, "Metall", ry, 1, -0.13, 0.13, rim - 0.145, rim - 0.115, out=0.016, nx=2, nz=1)
    _fpatch(p, "Metall", ry, 1, -hw + 0.03, hw - 0.03, zb + 0.05, zb + 0.19, out=0.05, nx=12, nz=1)
    _plate(p, half + 0.045, zb + 0.13, front=False, h=0.045)
    p.rod("Metall", (0, half, zb + 0.0), (0, half + 0.14, zb + 0.0), 0.028, segments=8)
    p.ball("Metall", 0, half + 0.13, zb + 0.05, 0.036, subdiv=2)
    # Fahrwerk, Trittbretter
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb)
    p.box("Reifen", -(hw - 0.18), -half + 0.3, zb - 0.10, hw - 0.18, half - 0.25, zb + 0.03)
    for s in (-1, 1):
        a, b = sorted((s * (hw - 0.09), s * (hw + 0.045)))
        p.box("Reifen", a, wf + r + 0.16, zb - 0.055, b, wr - r - 0.16, zb - 0.015)
        for y in (-0.9, 0.0, 0.8):
            p.rod("Reifen", (s * (hw - 0.25), y, zb), (s * (hw - 0.05), y, zb - 0.03), 0.02, segments=5)
    _axle(p, hw, wf, r, 0.27, "alloy", inset=0.015)
    _axle(p, hw, wr, r, 0.27, "alloy", inset=0.015)
    sh.door_info(name, -1.16, -0.30)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.006)


# ===========================================================================
# Oldtimer (Fünfziger-Jahre-Limousine, zweifarbig)
# ===========================================================================
def make_classic(name):
    """Pontonform der Fünfziger: rundliche Karosserie, Dach in der Zweitfarbe, Zierfeld zwischen Chromleisten,
    stehender Chromgrill, Rundscheinwerfer, Weißwandreifen, kleine Heckflossen."""
    length, width, zb, r, light_z = 4.40, 1.78, 0.32, 0.35, 0.72
    wf, wr = -1.30, 1.32
    glass = (-0.66, -0.26, 0.74, 1.20, 0.94, 1.46)
    top = [(-2.20, 0.80), (-1.95, 0.88), (-1.40, 0.92), (-0.66, 0.95), (1.20, 0.94), (1.85, 0.90), (2.20, 0.84)]
    p = Piece(name)
    sh = _Shell(length, width, zb, r, wf, wr, top, glass, pillars=(0.27,), tumble=0.20, rx=0.42, ry=0.42, gin=0.075, a_frame=0.07,
                c_frame=0.15, crown=0.10, crease=0.72, lean=0.22, flare=0.022, bow=0.13, end_round=0.18, pillar_w=0.022)
    sh.build(p, trim="Metall", pillar_role="Schornstein")
    hw, half, hf = sh.hw, sh.half, sh.hw_fn
    fy, ry = sh.front_y, sh.rear_y
    # Zierfeld in der Zweitfarbe zwischen zwei Chromleisten
    z1 = 0.735

    def lo(y):
        z = 0.60 + 0.06 * (y + 1.75) / 3.5
        for w in (wf, wr):
            d = abs(y - w) / (r + 0.11)
            if d < 1:
                z = max(z, zb + (r + 0.11) * math.sqrt(1 - d * d))
        return min(z, z1)
    _band(p, "Akzent", hf, -1.80, 1.86, lo, z1, n=40, out=0.0035)
    _hseam(p, hf, z1 + 0.006, -1.84, 1.90, rad=0.011, role_name="Metall", n=24, out=0.004)
    for (a, b) in ((-0.80, 0.82),):
        for s in (-1, 1):
            q = [(s * (hf(a + (b - a) * k / 10, lo(a + (b - a) * k / 10)) + 0.004), a + (b - a) * k / 10, lo(a + (b - a) * k / 10) - 0.004) for k in range(11)]
            p.tube("Metall", q, [0.009] * 11, sides=5, tip=False)
    for y in (-0.55, 0.27, 0.98):
        _seam(p, hf, y, zb + 0.11, 0.92)
    _hseam(p, hf, zb + 0.11, -0.55, 0.85)
    _handle(p, hf, 0.02, 0.83)
    _handle(p, hf, 0.70, 0.83)
    # Haube: Mittelgrat aus Chrom, Kühlerfigur, Fugen
    q = [(0, y, sh.top_z(0, y) + 0.004) for y in [-1.98 + 1.15 * k / 10 for k in range(11)]]
    p.tube("Metall", q, [0.010] * 11, sides=5, tip=False)
    p.ball("Metall", 0.0, -1.98, sh.top_z(0, -1.98) + 0.03, 0.03, subdiv=2, sy=3.0, sz=0.9)
    sh.hood_lines(p, -0.80, -1.86, 0.58, 0.44)
    for s in (-1, 1):                                                                 # Heckflossen
        p.prism("Lack", [(1.25, 0.86), (2.02, 0.74), (2.08, 0.96), (1.95, 0.975)], "x", s * (hw - 0.17) - 0.022, s * (hw - 0.17) + 0.022)
        xm = sh.gwf(1.0, -0.45)
        p.tube("Metall", [(s * (xm - 0.02), -0.50, 0.97), (s * (xm + 0.08), -0.50, 1.02)], [0.012, 0.010], sides=5, tip=False)
        p.rod("Metall", (s * (xm + 0.12), -0.53, 1.04), (s * (xm + 0.12), -0.475, 1.04), 0.035, 0.062, segments=14, smooth=True)
        p.rod("Glas", (s * (xm + 0.12), -0.475, 1.04), (s * (xm + 0.12), -0.470, 1.04), 0.055, segments=14, smooth=False)
    sh.wipers(p)
    # Front: Chromgrill (Mund mit Zähnen), Rundscheinwerfer im Chromring, Stoßstange mit Hörnern
    _fpatch(p, "Metall", fy, -1, -0.44, 0.44, lambda t: 0.52 + 0.05 * abs(2 * t - 1) ** 2, lambda t: 0.72 - 0.06 * abs(2 * t - 1) ** 2, out=0.025, nx=10)
    _fpatch(p, "Reifen", fy, -1, -0.40, 0.40, lambda t: 0.545 + 0.04 * abs(2 * t - 1) ** 2, lambda t: 0.695 - 0.05 * abs(2 * t - 1) ** 2, out=0.030, nx=10)
    for k in range(13):
        x = -0.36 + k * 0.06
        _fpatch(p, "Metall", fy, -1, x - 0.010, x + 0.010, 0.55 + 0.03 * abs(x / 0.4) ** 2, 0.69 - 0.04 * abs(x / 0.4) ** 2, out=0.045, nx=1, nz=2)
    for s in (-1, 1):
        x = s * (hw - 0.235)
        _round_lamp(p, "Leuchte", x, fy(x, light_z) + 0.0, light_z, 0.125)
        x = s * (hw - 0.27)
        _round_lamp(p, "Akzent", x, fy(x, 0.55) + 0.02, 0.55, 0.045)
        _round_lamp(p, "Ruecklicht", s * (hw - 0.17), ry(s * (hw - 0.19), 0.70) + 0.0, 0.70, 0.062, front=False)
        _round_lamp(p, "Ruecklicht", s * (hw - 0.17), ry(s * (hw - 0.19), 0.58) + 0.0, 0.58, 0.040, front=False)
    for d, f in ((-1, fy), (1, ry)):
        for (z, rad) in ((0.44, 0.042), (0.385, 0.034)):
            q = [(x, f(x, 0.44) + d * 0.075, z) for x in [(hw - 0.05) * (k / 8 - 1) for k in range(17)]]
            p.tube("Metall", q, [rad] * 17, sides=8, tip=False)
        for s in (-1, 1):
            x = s * 0.34
            y = f(x, 0.44) + d * 0.11
            p.ball("Metall", x, y, 0.47, 0.05, subdiv=2, sz=1.9)
        _plate(p, f(0.2, 0.44) + d * 0.125, 0.45, front=d < 0, h=0.05)
    p.rod("Metall", (0.45, half - 0.3, zb - 0.02), (0.45, half + 0.06, zb - 0.02), 0.028, segments=12)
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb, inner=0.32)
    p.box("Reifen", -(hw - 0.22), -half + 0.4, zb - 0.06, hw - 0.22, half - 0.4, zb + 0.04)
    _axle(p, hw, wf, r, 0.19, "classic", inset=0.055)
    _axle(p, hw, wr, r, 0.19, "classic", inset=0.055)
    sh.door_info(name, -0.55, 0.27)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.005)


# ===========================================================================
# Kastenwagen, Rettungswagen
# ===========================================================================
def make_van(name, ambulance=False):
    """Kastenwagen: kurze Haube, Frontscheibe geht in ein hohes Dach über. Rettungswagen: Fahrerhaus + Koffer."""
    length, width, zb, r, light_z = (5.2, 1.98, 0.32, 0.34, 0.76) if not ambulance else (6.0, 2.10, 0.34, 0.36, 0.80)
    half, hw = length / 2, width / 2
    f = -half
    wf, wr = f + 0.88, (half - 1.05 if not ambulance else half - 1.55)
    p = Piece(name)
    if not ambulance:
        glass = (f + 0.62, f + 1.34, half - 0.12, half - 0.03, 1.18, 2.12)
        top = [(f, 0.96), (f + 0.25, 1.06), (f + 0.62, 1.18), (half, 1.18)]
        cab_end = -0.92
    else:
        glass = (f + 0.66, f + 1.36, -1.10, -1.00, 1.24, 2.12)
        top = [(f, 1.00), (f + 0.25, 1.10), (f + 0.66, 1.24), (half, 1.24)]
        cab_end = -1.12
    ws = glass[0]
    y_d0 = f + 0.92                                       # Vorderkante Tür
    sh = _Shell(length, width - (0.06 if ambulance else 0.0), zb, r, wf, wr, top, glass, windows=(ws, cab_end - 0.05), tumble=0.10,
                rx=0.28, ry=0.24, gin=0.012, a_frame=0.11, c_frame=0.10, rear_glass=False, crown=0.05, crease=0.55, lean=0.03,
                flare=0.02, bow=0.09, end_round=0.10)
    sh.build(p, snow=False)
    hf = sh.hw_fn
    gw = sh.gwf

    def side(y, z):                                       # Außenwand über und unter der Gürtellinie
        return hf(y, z) if z < sh.belt - 0.02 else gw(z, y)
    fy, ry = sh.front_y, sh.rear_y
    sh.wipers(p)
    sh.hood_lines(p, ws - 0.08, f + 0.16, sh.gw0 - 0.10, hw - 0.30)
    # Türfugen, Griffe, Spiegel
    for y in (y_d0, cab_end):
        _seam(p, hf, y, zb + 0.12, 1.15)
    _hseam(p, hf, zb + 0.12, y_d0, cab_end)
    _handle(p, hf, cab_end - 0.26, 1.06, "Reifen")
    _mirrors(p, gw(1.40, y_d0 + 0.05), y_d0 + 0.02, 1.38, "Reifen", big=True)
    # Front
    for s in (-1, 1):
        _fpatch(p, "Reifen", fy, -1, s * (hw - 0.44), s * (hw - 0.06), lambda t: light_z - 0.09, lambda t: light_z + 0.06 + 0.10 * t, out=0.004, nx=7)
        for (u0, u1) in ((0.40, 0.27), (0.24, 0.13)):
            _fpatch(p, "Leuchte", fy, -1, s * (hw - u0), s * (hw - u1), light_z - 0.045, light_z + 0.05, out=0.014, nx=3, nz=1)
    _fpatch(p, "Reifen", fy, -1, -(hw - 0.48), hw - 0.48, light_z - 0.10, light_z + 0.075, out=0.005, nx=6)
    for k in range(4):
        z = light_z - 0.07 + k * 0.04
        _fpatch(p, "Metall", fy, -1, -(hw - 0.51), hw - 0.51, z - 0.005, z + 0.005, out=0.014, nx=6, nz=1)
    y = fy(0, light_z)
    p.rod("Metall", (0, y + 0.01, light_z), (0, y - 0.028, light_z), 0.055, 0.048, segments=18, smooth=False)
    _fpatch(p, "Reifen", fy, -1, -hw + 0.05, hw - 0.05, zb + 0.05, zb + 0.23, out=0.026, nx=14, nz=2)
    _fpatch(p, "Lack", fy, -1, -hw + 0.34, hw - 0.34, zb + 0.065, zb + 0.085, out=0.034, nx=8, nz=1)
    _plate(p, fy(0.2, zb + 0.16) - 0.03, zb + 0.16, front=True)
    for s in (-1, 1):
        x = s * (hw - 0.26)
        p.rod("Leuchte", (x, fy(x, zb + 0.13), zb + 0.13), (x, fy(x, zb + 0.13) - 0.036, zb + 0.13), 0.035, segments=12, smooth=False)
    if not ambulance:
        # Laderaum: Streifen, Schiebetür mit Laufschiene, Sicken, Dachschnee zwischen Rippen
        y1 = half - 0.10
        _band(p, "Akzent", hf, cab_end + 0.06, y1 - 0.02, lambda q: 0.92, 1.10, n=18, out=0.004)
        _band(p, "Akzent", lambda q, z: gw(z, q), cab_end + 0.06, y1 - 0.02, 1.32, 1.38, n=18, out=0.004, nz=1)
        for y in (cab_end + 0.14, cab_end + 1.22):
            _seam(p, side, y, zb + 0.14, 1.16)
            _seam(p, lambda q, z: gw(z, q), y, 1.20, 1.98)
        _hseam(p, lambda q, z: gw(z, q), 1.98, cab_end + 0.14, cab_end + 1.22)
        _hseam(p, hf, 1.135, cab_end + 1.24, y1 - 0.06, rad=0.013, role_name="Reifen", n=8)
        _handle(p, hf, cab_end + 0.20, 0.86, "Reifen")
        _band(p, "Reifen", hf, wf + r + 0.12, wr - r - 0.12, zb + 0.02, zb + 0.16, out=0.014)
        n = 5
        y0 = glass[1] + 0.10
        for k in range(n):                                                            # Schneefelder zwischen Dachsicken
            a = y0 + k * (y1 - 0.06 - y0) / n
            sh.snow_cap(p, a + 0.035, a + (y1 - 0.06 - y0) / n - 0.035, h=0.016, un=0.88)
        # Hecktüren mit Fenstern, Scharnieren, Griff
        yb = lambda x, z: glass[3] - (0.09 * max(0.0, z - sh.belt) / (sh.roof + 0.05 - sh.belt)) if z > sh.belt else ry(x, z)
        for s in (-1, 1):
            _fpatch(p, "Reifen", yb, 1, s * 0.10, s * (hw - 0.22), 1.42, 1.93, out=0.022, nx=3)
            _fpatch(p, "Glas", yb, 1, s * 0.125, s * (hw - 0.245), 1.445, 1.905, out=0.028, nx=3)
            for z in (1.32, 1.90):                                                     # Scharniere an der Türkante
                x = gw(z, glass[3] - 0.10) - 0.05
                _fpatch(p, "Reifen", yb, 1, s * (x - 0.07), s * x, z, z + 0.05, out=0.022, nx=1, nz=1)
            _fpatch(p, "Reifen", ry, 1, s * (hw - 0.17), s * (hw - 0.05), 0.70, 1.08, out=0.006, nx=4)
            _fpatch(p, "Ruecklicht", ry, 1, s * (hw - 0.158), s * (hw - 0.062), 0.90, 1.065, out=0.016, nx=3, nz=1)
            _fpatch(p, "Wand", ry, 1, s * (hw - 0.158), s * (hw - 0.062), 0.835, 0.89, out=0.014, nx=3, nz=1)
            _fpatch(p, "Ruecklicht", ry, 1, s * (hw - 0.158), s * (hw - 0.062), 0.715, 0.825, out=0.014, nx=3, nz=1)
        _fpatch(p, "Reifen", yb, 1, -0.007, 0.007, 1.19, 2.08, out=0.006, nx=1, nz=3)
        _fpatch(p, "Reifen", ry, 1, -0.007, 0.007, zb + 0.24, 1.16, out=0.006, nx=1, nz=3)
        p.box("Reifen", 0.05, half - 0.02, 1.00, 0.22, half + 0.03, 1.05)
        _plate(p, half + 0.008, 0.74, front=False)
    else:
        # Koffer: gerundete Kanten, Warnstreifen, Türen, Fenster, Blaulicht rundum
        _lightbar(p, glass[1] + 0.22, sh.top_z(0.4, glass[1] + 0.22) - 0.005, hw - 0.30, length=0.24)
        k0, k1 = glass[2] - 0.10, half - 0.02
        bw = hw + 0.02
        rows = [(0.62, 0.0), (1.10, 0.0), (1.20, 0.0), (2.62, 0.0), (2.70, 0.02), (2.755, 0.055), (2.775, 0.10)]
        box = _Hull(k0, k1, bw, rows, front=(0.10, 0.10), rear=(0.06, 0.06), crown=0.03, arches=[(wr, r + 0.10, r)])
        box.build(p, lambda y, j: "Kasten", lambda fr, j: "Kasten", roof_role="Kasten")
        box.snow_cap(p, k0 + 0.45, k1 - 0.40, margin=0.22)
        bx = lambda q, z: bw
        _band(p, "Akzent", bx, k0 + 0.12, k1 - 0.08, 1.38, 1.60, n=4, out=0.005, nz=1)
        _band(p, "Akzent", bx, k0 + 0.12, k1 - 0.08, 2.46, 2.53, n=4, out=0.005, nz=1)
        for s in (-1, 1):
            for (a, b, z0, z1) in ((k0 + 0.34, k0 + 1.18, 1.82, 2.30), (k0 + 1.72, k0 + 2.38, 1.82, 2.30)):
                xa, xb = sorted((s * (bw - 0.01), s * (bw + 0.008)))
                p.box("Reifen", xa, a - 0.03, z0 - 0.03, xb, b + 0.03, z1 + 0.03)
                xa, xb = sorted((s * (bw - 0.01), s * (bw + 0.014)))
                p.box("Glas", xa, a, z0, xb, b, z1)
            for y in (k0 + 1.62, k0 + 2.48):                                          # Seitentür
                p.tube("Reifen", [(s * (bw - 0.001), y, 0.70), (s * (bw - 0.001), y, 2.40)], [0.007, 0.007], sides=4, smooth=False, tip=False)
            p.tube("Reifen", [(s * (bw - 0.001), k0 + 1.62, 2.40), (s * (bw - 0.001), k0 + 2.48, 2.40)], [0.007] * 2, sides=4, smooth=False, tip=False)
            # Kreuz im Warnstreifenfeld (neutrales Zeichen) und Griff
            xa, xb = sorted((s * (bw - 0.01), s * (bw + 0.010)))
            c = 0.5 * (k0 + 0.34 + k0 + 1.18)
            p.box("Tuer", xa, c - 0.055, 1.00, xb, c + 0.055, 1.30)
            p.box("Tuer", xa, c - 0.15, 1.095, xb, c + 0.15, 1.205)
            p.box("Metall", *(sorted((s * bw, s * (bw + 0.03)))[0], k0 + 1.70, 1.28), sorted((s * bw, s * (bw + 0.03)))[1], k0 + 1.86, 1.31)
            for y in (k0 + 0.10, k1 - 0.32):                                          # Eckblaulichter
                a, b = sorted((s * (bw - 0.27), s * (bw - 0.09)))
                p.box("Reifen", a - 0.01, y - 0.01, 2.74, b + 0.01, y + 0.21, 2.80)
                p.prism("Tuer", [(y, 2.80), (y + 0.20, 2.80), (y + 0.17, 2.90), (y + 0.03, 2.90)], "x", a, b)
            # Hecktüren
            a, b = sorted((s * 0.14, s * 0.80))
            p.box("Reifen", a - 0.025, k1 - 0.01, 1.825, b + 0.025, k1 + 0.008, 2.375)
            p.box("Glas", a, k1 - 0.01, 1.85, b, k1 + 0.014, 2.35)
            a, b = sorted((s * 0.02, s * (bw - 0.08)))
            p.box("Akzent", a, k1 - 0.01, 1.38, b, k1 + 0.006, 1.60)
            p.box("Metall", *(sorted((s * 0.05, s * 0.09))[0], k1, 1.10), sorted((s * 0.05, s * 0.09))[1], k1 + 0.035, 1.34)
            _rect_lamp(p, "Ruecklicht", s * (bw - 0.20), s * (bw - 0.07), k1, 0.74, 1.06, front=False)
            _rect_lamp(p, "Ruecklicht", s * (bw - 0.24), s * (bw - 0.09), k1, 2.56, 2.63, front=False)
        p.box("Reifen", -0.006, k1 - 0.01, 0.66, 0.006, k1 + 0.008, 2.60)
        p.box("Metall", -(hw - 0.10), k1 - 0.10, 0.44, hw - 0.10, k1 + 0.16, 0.50)       # Trittstufe
        p.box("Reifen", -(hw - 0.14), k1 - 0.06, 0.50, hw - 0.14, k1 + 0.145, 0.512)
        _plate(p, k1 + 0.004, 0.86, front=False)
        p.box("Reifen", -(hw - 0.20), k0, 0.36, hw - 0.20, k1 - 0.05, 0.66)
    if not ambulance:
        _fpatch(p, "Reifen", ry, 1, -hw + 0.05, hw - 0.05, zb + 0.05, zb + 0.22, out=0.05, nx=10, nz=1)
    for y in (wf, wr):
        _arch_liner(p, hw, y, r, zb)
    p.box("Reifen", -(hw - 0.18), -half + 0.3, zb - 0.08, hw - 0.18, half - 0.25, zb + 0.03)
    _axle(p, hw, wf, r, 0.24, "steel", inset=0.035)
    _axle(p, hw, wr, r, 0.24, "steel", inset=0.035)
    sh.door_info(name, y_d0, cab_end)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.008)


# ===========================================================================
# Lkw (Koffer, Müllwagen, Winterdienst, Feuerwehr)
# ===========================================================================
def _truck_cab(p, yf, hw, zb, cab_len, top, light_z, crew=False, beacon=None, wheel_y=None, r=0.5):
    """Frontlenker-Fahrerhaus aus einer Hülle: gewölbte Frontscheibe bis in die Ecken, Türen, Radhaus, Grill, Stoßfänger."""
    y1 = yf + cab_len
    z0 = 0.52
    zw0, zw1 = top - 1.00, top - 0.24
    door_end = yf + (cab_len * 0.52 if crew else cab_len - 0.24)
    rows = [(z0, 0.03), (0.75, 0.01), (1.00, 0.0), (zw0 - 0.28, 0.0), (zw0 - 0.02, 0.0), (zw0 + 0.04, 0.004), (0.5 * (zw0 + zw1), 0.022),
            (zw1, 0.045), (zw1 + 0.05, 0.05), (top - 0.09, 0.07), (top - 0.03, 0.11), (top, 0.18)]
    jw0, jw1 = 5, 7                                       # Bänder der Scheiben
    pil = yf + 0.30

    def rake(z):
        return 0.0 if z < zw0 else 0.13 * ((z - zw0) / (top - zw0)) ** 1.3
    wy = wheel_y if wheel_y is not None else yf + 1.0
    ex = [pil, pil + 0.07, door_end - 0.05, door_end + 0.05, y1 - 0.16]
    if crew:
        ex += [y1 - 0.62]
    hull = _Hull(yf, y1, hw, rows, front=(0.34, 0.26), rear=(0.07, 0.07), rake_f=rake, rake_len=1.0, extra=ex, crown=0.05, step=0.3,
                 arches=[(wy, r + 0.09, r)])

    def side(y, j):
        if jw0 <= j < jw1:
            if y < pil or pil + 0.07 < y < door_end - 0.05:
                return "Glas"
            if crew and door_end + 0.05 < y < y1 - 0.16:
                return "Glas"
            return "Reifen" if y < pil + 0.07 else "Lack"
        return "Reifen" if j == jw0 - 1 and y < door_end else "Lack"
    hull.build(p, side, lambda front, j: ("Glas" if jw0 <= j < jw1 else ("Reifen" if j == jw0 - 1 else "Lack")) if front else "Lack")
    hull.snow_cap(p, yf + 0.34, y1 - 0.12, margin=0.10)
    fy = hull.front_y

    def side_x(y, z):
        return hull.hw_at(y, z)
    # Türfugen, Griffe, Fensterleisten
    for y in (pil + 0.03, door_end) + ((y1 - 0.10,) if crew else ()):
        zlow = max(z0 + 0.10, r + (r + 0.12) * math.sqrt(max(0.0, 1 - ((y - wy) / (r + 0.12)) ** 2)) if abs(y - wy) < r + 0.12 else 0)
        _seam(p, side_x, y + 0.02, zlow, zw0 - 0.04)
    for ye in ((door_end, y1 - 0.12) if crew else (door_end,)):
        for s in (-1, 1):
            x = hw
            a, b = sorted((s * (x - 0.01), s * (x + 0.004)))
            p.box("Reifen", a, ye - 0.27, zw0 - 0.17, b, ye - 0.07, zw0 - 0.11)
            a, b = sorted((s * (x + 0.004), s * (x + 0.022)))
            p.box("Metall", a, ye - 0.25, zw0 - 0.145, b, ye - 0.09, zw0 - 0.125)
    # Radlaufkante, Trittstufen vor dem Rad
    for s in (-1, 1):
        q = [(s * (hw + 0.012), wy + (r + 0.10) * math.cos(a), r + (r + 0.10) * math.sin(a)) for a in [math.radians(6 + 168 * k / 14) for k in range(15)]]
        p.tube("Reifen", q, [0.032] * 15, sides=6, tip=False)
        for z in (0.60, 0.88):
            yb = min(wy - r - 0.13, yf + 0.52)
            if yb - yf > 0.30:
                a, b = sorted((s * (hw - 0.20), s * (hw + 0.012)))
                p.box("Reifen", a, yf + 0.22, z, b, yb, z + 0.10)
                p.box("Metall", a, yf + 0.24, z + 0.005, sorted((s * (hw - 0.20), s * (hw + 0.018)))[1], yb - 0.02, z + 0.018)
    # Spiegel am Bügel: großer Hauptspiegel, Weitwinkel darunter
    for s in (-1, 1):
        x0, x1 = hw - 0.06, hw + 0.22
        p.tube("Reifen", [(s * x0, yf + 0.26, zw1 + 0.03), (s * x1, yf + 0.04, zw1 + 0.03), (s * x1, yf + 0.03, zw0 + 0.12), (s * x0, yf + 0.24, zw0 + 0.10)],
               [0.018] * 4, sides=6, tip=False)
        a, b = sorted((s * (x1 - 0.10), s * (x1 + 0.10)))
        p.box("Lack", a, yf - 0.015, zw0 + 0.34, b, yf + 0.075, zw1 + 0.0)
        p.box("Glas", a + 0.012, yf + 0.075, zw0 + 0.355, b - 0.012, yf + 0.083, zw1 - 0.015)
        p.box("Lack", a, yf - 0.015, zw0 + 0.11, b, yf + 0.075, zw0 + 0.31)
        p.box("Glas", a + 0.012, yf + 0.075, zw0 + 0.122, b - 0.012, yf + 0.083, zw0 + 0.298)
    # Scheibenwischer, Sonnenblende mit Umrissleuchten
    for (xa, xb) in ((-0.80, -0.18), (0.02, 0.64)):
        _wiper(p, (xa, fy(xa, zw0 + 0.03) - 0.014, zw0 + 0.02), (xb, fy(xb, zw0 + 0.16) - 0.014, zw0 + 0.14))
    zv = zw1 + 0.05
    n = 12
    va = [(x, fy(x, zv) + 0.02, zv + 0.035) for x in [(hw - 0.12) * (2 * k / n - 1) for k in range(n + 1)]]
    vb = [(x, y - 0.19, z - 0.055) for (x, y, z) in va]
    p.sheet("Lack", [va, vb])
    p.sheet("Reifen", [[(x, y, z - 0.012) for (x, y, z) in va], [(x, y, z - 0.012) for (x, y, z) in vb]], up_hint=Vector((0, 0, -1)))
    for x in (-0.62, -0.31, 0.0, 0.31, 0.62):
        p.box("Leuchte", x - 0.05, fy(x, top - 0.07) - 0.018, top - 0.105, x + 0.05, fy(x, top - 0.07) + 0.04, top - 0.07)
    # Grill mit Lamellen, Zeichen, Wartungsklappe
    g0, g1 = light_z + 0.17, zw0 - 0.08
    xg = hw - 0.36
    _fpatch(p, "Reifen", fy, -1, -xg, xg, g0, g1, out=0.006, nx=8)
    m = max(3, int((g1 - g0) / 0.075))
    for k in range(m):
        z = g0 + 0.03 + k * (g1 - g0 - 0.06) / (m - 1)
        _fpatch(p, "Lack", fy, -1, -xg + 0.03, xg - 0.03, z - 0.016, z + 0.016, out=0.026, nx=8, nz=1)
    y = fy(0, g1 - 0.08)
    p.rod("Metall", (0, y - 0.02, g1 - 0.08), (0, y - 0.045, g1 - 0.08), 0.075, 0.066, segments=20, smooth=False)
    # Stoßfänger: umlaufend, Scheinwerfer eingelassen, Kennzeichen, Tritt
    zb0, zb1 = 0.44, light_z + 0.14
    _fpatch(p, "Reifen", fy, -1, -hw + 0.02, hw - 0.02, zb0, zb1, out=0.075, nx=18, nz=3, back=0.02)
    fb = lambda x, z: fy(x, z) - 0.075
    _fpatch(p, "Lack", fb, -1, -hw + 0.05, hw - 0.05, zb1 - 0.055, zb1 - 0.018, out=0.008, nx=16, nz=1, back=0.02)
    for s in (-1, 1):
        _fpatch(p, "Metall", fb, -1, s * (hw - 0.50), s * (hw - 0.12), light_z - 0.10, light_z + 0.07, out=0.006, nx=6, nz=1, back=0.02)
        _fpatch(p, "Leuchte", fb, -1, s * (hw - 0.485), s * (hw - 0.33), light_z - 0.085, light_z + 0.055, out=0.018, nx=3, nz=1, back=0.02)
        _fpatch(p, "Leuchte", fb, -1, s * (hw - 0.31), s * (hw - 0.19), light_z - 0.085, light_z + 0.055, out=0.018, nx=3, nz=1, back=0.02)
        x = s * (hw - 0.42)
        p.rod("Leuchte", (x, fb(x, 0.60) + 0.01, 0.60), (x, fb(x, 0.60) - 0.014, 0.60), 0.05, segments=14, smooth=False)
    _fpatch(p, "Metall", fb, -1, -0.42, 0.42, zb0 + 0.03, zb0 + 0.05, out=0.008, nx=6, nz=1, back=0.02)
    _plate(p, fb(0.2, 0.66) - 0.008, 0.66, front=True)
    if beacon:
        for s in (-1, 1):
            _beacon(p, s * (hw - 0.36), yf + 0.52, top + 0.02, beacon)
    y_d = pil + 0.05
    _CAR_DOORS.append(dict(name=p.name, hw_fn=side_x, gwf=lambda z: hw - hull._inset(z), y0=y_d, y1=door_end, zb=max(zb - 0.12, 0.6),
                           belt=zw0 + 0.04, roof=zw1 + 0.02, y_a=pil + 0.03, y_a2=pil + 0.03 + rake(zw1) * 0.68,
                           y_c=door_end + 1.0, y_c2=door_end + 1.0))
    return y1


def _chassis(p, hw, y0, y1, zb, r, wheels, dual_from=1, style="steel", tank=True, guards=True):
    """Leiterrahmen mit Querträgern, Tank, Batteriekasten, Seitenschutz, Kotflügel und Räder (hinten Zwillinge)."""
    for s in (-1, 1):
        p.box("Reifen", s * 0.45 - 0.05, y0, zb - 0.28, s * 0.45 + 0.05, y1, zb - 0.02)
    for y in [y0 + 0.5 + k * 1.1 for k in range(int((y1 - y0 - 0.6) / 1.1) + 1)]:
        p.box("Reifen", -0.45, y - 0.04, zb - 0.22, 0.45, y + 0.04, zb - 0.08)
    p.rod("Metall", (0, wheels[0], r), (0, wheels[-1], r + 0.05), 0.045, segments=8)               # Kardanwelle
    a = wheels[0] + r + 0.40
    b = wheels[1] - r - 0.30
    if b - a > 0.7:
        x = -(hw - 0.33)
        if tank:
            y2 = min(b, a + 0.95)
            p.rod("Metall", (x, a, zb - 0.34), (x, y2, zb - 0.34), 0.25, segments=20, smooth=True)
            for y in (a + 0.18, y2 - 0.18):
                p.rod("Reifen", (x, y - 0.02, zb - 0.34), (x, y + 0.02, zb - 0.34), 0.258, segments=20, smooth=True)
            p.cyl("Reifen", zb - 0.12, zb - 0.06, 0.06, 0.06, segments=10, x=x, y=a + 0.38)
        else:
            p.box("Reifen", x - 0.24, a, zb - 0.55, x + 0.24, min(b, a + 0.9), zb - 0.10)
        x = hw - 0.33
        p.box("Reifen", x - 0.24, a, zb - 0.52, x + 0.24, a + 0.55, zb - 0.10)
        p.box("Metall", x + 0.24, a + 0.05, zb - 0.47, x + 0.246, a + 0.50, zb - 0.15)
        for s in (-1, 1):                                                             # Seitenschutz
            for z in (zb - 0.52, zb - 0.28):
                y2 = a + (1.0 if s < 0 else 0.62)
                if b - y2 > 0.4:
                    q0, q1 = sorted((s * (hw - 0.06), s * (hw - 0.03)))
                    p.box("Metall", q0, y2, z, q1, b, z + 0.09)
    p.box("Metall", -(hw - 0.10), y1 - 0.08, zb - 0.52, hw - 0.10, y1 + 0.0, zb - 0.40)               # Unterfahrschutz
    for s in (-1, 1):
        p.box("Reifen", s * 0.45 - 0.04, y1 - 0.12, zb - 0.50, s * 0.45 + 0.04, y1 - 0.06, zb - 0.1)
    for i, y in enumerate(wheels):
        dual = i >= dual_from
        _axle(p, hw, y, r, 0.30, style, dual=dual, inset=0.02)
        p.rod("Reifen", (-(hw - 0.3), y, r), (hw - 0.3, y, r), 0.09, segments=8)
        if guards and dual:
            for s in (-1, 1):                                                         # runder Kotflügel, Schmutzfänger
                rows = [[(x, y + (r + 0.07) * math.cos(a2), r + (r + 0.07) * math.sin(a2)) for x in (s * (hw - 0.64), s * (hw + 0.005))]
                        for a2 in [math.radians(12 + 156 * k / 12) for k in range(13)]]
                p.sheet("Reifen", rows)
                rows2 = [[(x, yy, z - 0.012) for (x, yy, z) in row] for row in rows]
                p.sheet("Reifen", rows2, up_hint=Vector((0, 0, -1)))
                if i == len(wheels) - 1:
                    q0, q1 = sorted((s * (hw - 0.62), s * (hw - 0.02)))
                    p.box("Reifen", q0, y + r + 0.06, r * 0.35, q1, y + r + 0.075, r + 0.12)


def _rear_lights(p, hw, yr, z):
    for s in (-1, 1):
        _rect_lamp(p, "Ruecklicht", s * (hw - 0.44), s * (hw - 0.12), yr, z - 0.07, z + 0.07, front=False)
        p.box("Wand", *(sorted((s * (hw - 0.10), s * (hw - 0.04)))[0], yr, z - 0.06), sorted((s * (hw - 0.10), s * (hw - 0.04)))[1], yr + 0.03, z + 0.06)


def _box_body(p, k0, k1, hw, z0, z1, role_name="Kasten", rad=0.05, snow=True):
    """Aufbau mit gerundeten Kanten und Schneedecke."""
    rows = [(z0, 0.0), (z0 + 0.4, 0.0), (z1 - rad * 1.6, 0.0), (z1 - rad * 0.7, rad * 0.25), (z1 - rad * 0.2, rad * 0.65), (z1, rad * 1.3)]
    h = _Hull(k0, k1, hw, rows, front=(rad, rad), rear=(rad, rad), crown=0.025, step=0.8)
    h.build(p, lambda y, j: role_name, lambda fr, j: role_name, roof_role=role_name)
    if snow:
        h.snow_cap(p, k0 + 0.10, k1 - 0.10, margin=0.09)
    return h


def make_truck_box(name):
    """Koffer-Lkw (7,5 t): Fahrerhaus mit Windleitblech, Koffer mit Alu-Kanten, Hecktüren und Ladebordwand."""
    length, width, zb, r, light_z = 7.6, 2.45, 1.0, 0.48, 0.86
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.12
    wy = yf + 1.0
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 1.75, 2.75, light_z, wheel_y=wy, r=r)
    k0, k1 = y1 + 0.12, half - 0.06
    _box_body(p, k0, k1, hw, zb, 3.55)
    # Windleitblech auf dem Dach
    rows = []
    for k in range(7):
        t = k / 6
        y = yf + 0.62 + 1.02 * t
        z = 2.78 + 0.72 * (1 - (1 - t) ** 2)
        w = hw - 0.30 + 0.12 * t
        rows.append([(-w, y + 0.10, z - 0.10), (-w + 0.14, y, z), (0, y - 0.03, z + 0.02), (w - 0.14, y, z), (w, y + 0.10, z - 0.10)])
    p.sheet("Lack", rows, up_hint=Vector((0, -1, 1)))
    for s in (-1, 1):
        w = hw - 0.30
        pr = [(yf + 0.72, 2.70)] + [(row[0][1], row[0][2]) for row in rows] + [(rows[-1][0][1], 2.72)]
        a, b = sorted((s * (w + 0.02), s * (w + 0.05)))
        p.prism("Lack", pr, "x", a, b)
        for y in (k0 + 0.01, k1 - 0.01):
            a, b = sorted((s * (hw - 0.07), s * (hw + 0.012)))
            p.box("Metall", a, y - 0.05, zb, b, y + 0.05, 3.47)                         # Eckprofile
        a, b = sorted((s * (hw - 0.02), s * (hw + 0.010)))
        p.box("Metall", a, k0, zb - 0.02, b, k1, zb + 0.09)
        p.box("Metall", a, k0 + 0.05, 3.42, b, k1 - 0.05, 3.47)
        a, b = sorted((s * (hw - 0.01), s * (hw + 0.006)))
        p.prism("Akzent", [(k0 + 0.10, zb + 0.30), (k1 - 0.10, zb + 0.30), (k1 - 0.10, zb + 0.62), (k0 + 1.7, zb + 0.62), (k0 + 0.9, zb + 1.35),
                           (k0 + 0.10, zb + 1.35)], "x", a, b)                         # Schwung in der Hausfarbe
        p.box("Akzent", a, k0 + 0.10, 3.20, b, k1 - 0.10, 3.28)
        for y in (k0 + 0.35, 0.5 * (k0 + k1), k1 - 0.35):
            p.box("Akzent", a, y - 0.05, zb - 0.01, sorted((s * hw, s * (hw + 0.02)))[1], y + 0.05, zb + 0.05)   # Seitenmarkierung
    # Heck: Türflügel, Verschlussstangen, Scharniere, Ladebordwand
    p.box("Metall", -hw + 0.03, k1 - 0.03, 3.40, hw - 0.03, k1 + 0.02, 3.48)
    p.box("Reifen", -0.006, k1 - 0.01, zb + 0.55, 0.006, k1 + 0.012, 3.40)
    for x in (-0.62, -0.18, 0.18, 0.62):
        p.rod("Metall", (x, k1 + 0.03, zb + 0.55), (x, k1 + 0.03, 3.38), 0.018, segments=6)
        p.box("Metall", x - 0.08, k1 + 0.03, 1.95, x + 0.04, k1 + 0.055, 2.0)
    for s in (-1, 1):
        for z in (1.75, 2.35, 3.05):
            a, b = sorted((s * (hw - 0.20), s * (hw - 0.02)))
            p.box("Metall", a, k1 - 0.01, z, b, k1 + 0.025, z + 0.05)
    p.box("Metall", -hw + 0.06, k1 + 0.02, zb - 0.02, hw - 0.06, k1 + 0.09, zb + 0.52)
    for k in range(4):
        p.box("Reifen", -hw + 0.12, k1 + 0.09, zb + 0.06 + k * 0.12, hw - 0.12, k1 + 0.097, zb + 0.075 + k * 0.12)
    _rear_lights(p, hw, k1 + 0.02, zb - 0.16)
    _plate(p, k1 + 0.02, zb - 0.32, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, k1, zb, r, [wy, half - 1.6])
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.010)


def make_truck_garbage(name):
    """Müllwagen: Pressaufbau mit Rippen, Schüttung mit Tonnenlift hinten, Warnstreifen, Rundumleuchten."""
    length, width, zb, r, light_z = 8.4, 2.5, 1.0, 0.50, 0.88
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.12
    wy = yf + 1.05
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 2.1, 2.80, light_z, crew=True, beacon="Schild", wheel_y=wy, r=r)
    k0, k1 = y1 + 0.12, half - 1.25
    x = hw - 0.08
    _tprism = [(k0, zb + 0.02), (k1, zb + 0.02), (k1, 3.38), (k0 + 0.30, 3.30), (k0, 3.02)]
    p.prism("Kasten", _tprism, "x", -x, x)
    p.prism("Dach", [(k0 + 0.34, 3.30), (k1 - 0.04, 3.375), (k1 - 0.04, 3.40), (k0 + 0.34, 3.33)], "x", -x + 0.08, x - 0.08)
    for s in (-1, 1):
        n = 7
        for k in range(n):                                                            # Hohlprofil-Rippen
            y = k0 + 0.14 + k * (k1 - k0 - 0.28) / (n - 1)
            a, b = sorted((s * (x - 0.01), s * (x + 0.05)))
            p.prism("Kasten", [(y - 0.06, zb + 0.10), (y + 0.06, zb + 0.10), (y + 0.06, 3.02), (y - 0.06, 3.02)], "x", a, b)
        a, b = sorted((s * (x - 0.01), s * (x + 0.06)))
        for z in (zb + 0.02, 3.0):
            p.box("Kasten", a, k0, z, b, k1, z + 0.10)
        a, b = sorted((s * (x + 0.045), s * (x + 0.056)))
        p.box("Akzent", a, k0 + 0.08, zb + 0.28, b, k1 - 0.08, zb + 0.50)
        a, b = sorted((s * (x + 0.045), s * (x + 0.060)))
        p.box("Akzent", a, k0 + 0.7, 1.95, b, k1 - 0.7, 2.62)                           # Schriftfeld mit Kreislauf-Zeichen
        c = 0.5 * (k0 + k1)
        for q in range(3):
            pts = [(s * (x + 0.066), c + 0.22 * math.cos(t), 2.285 + 0.22 * math.sin(t))
                   for t in [math.radians(120 * q + 12 + 84 * m / 6) for m in range(7)]]
            p.tube("Kasten", pts, [0.030] * 5 + [0.055, 0.004], sides=5, tip=False)
    # Schüttung: gerundete Heckwanne, Öffnung, Hydraulik
    h0 = k1 + 0.02
    prof = [(h0, zb - 0.20), (h0 + 0.70, zb - 0.22), (h0 + 0.98, zb - 0.05), (h0 + 1.10, zb + 0.25), (h0 + 1.10, zb + 0.62), (h0 + 0.98, zb + 0.95),
            (h0 + 0.80, 2.75), (h0 + 0.62, 3.20), (h0 + 0.42, 3.38), (h0, 3.40)]
    p.prism("Kasten", prof, "x", -(hw - 0.09), hw - 0.09)
    for s in (-1, 1):
        a, b = sorted((s * (hw - 0.10), s * (hw - 0.03)))
        p.prism("Metall", [(h0 + 0.02, 3.20), (h0 + 0.16, 3.20), (h0 + 0.98, zb + 0.28), (h0 + 0.86, zb + 0.20)], "x", a, b)      # Seitenwange
        p.rod("Metall", (s * (hw - 0.02), h0 + 0.10, 2.95), (s * (hw - 0.02), h0 + 0.62, 1.75), 0.045, segments=10)
        p.rod("Reifen", (s * (hw - 0.02), h0 + 0.36, 2.35), (s * (hw - 0.02), h0 + 0.62, 1.75), 0.06, segments=10)
    p.prism("Reifen", [(h0 + 0.90, zb + 0.42), (h0 + 1.115, zb + 0.42), (h0 + 1.115, zb + 0.62), (h0 + 0.985, zb + 0.97), (h0 + 0.90, 2.20), (h0 + 0.80, 2.20)],
            "x", -(hw - 0.24), hw - 0.24)
    for k in range(2):                                                                # Tonnenlift: Kamm mit Aufnahme
        x0 = -0.95 + k * 1.0
        p.box("Metall", x0, h0 + 1.10, zb + 0.10, x0 + 0.90, h0 + 1.16, zb + 0.42)
        p.box("Akzent", x0 + 0.05, h0 + 1.10, zb + 0.42, x0 + 0.85, h0 + 1.20, zb + 0.47)
        for q in range(6):
            p.box("Metall", x0 + 0.08 + q * 0.14, h0 + 1.17, zb + 0.47, x0 + 0.12 + q * 0.14, h0 + 1.20, zb + 0.52)
        for q in (0.12, 0.78):
            p.rod("Metall", (x0 + q, h0 + 1.05, zb - 0.02), (x0 + q, h0 + 1.13, zb + 0.30), 0.03, segments=8)
    for k in range(10):                                                               # Warnschraffur
        w = 2 * (hw - 0.12) / 10
        xx = -(hw - 0.12) + k * w
        p.box("Akzent" if k % 2 == 0 else "Ruecklicht", xx, h0 + 0.60, 2.62, xx + w, h0 + 0.855, 2.78)
    for s in (-1, 1):
        a, b = sorted((s * (hw - 0.45), s * (hw - 0.02)))
        p.box("Metall", a, h0 + 1.0, zb - 0.46, b, h0 + 1.24, zb - 0.42)               # Trittbretter, Haltestangen
        p.tube("Metall", [(s * (hw - 0.06), h0 + 1.02, zb + 0.55), (s * (hw - 0.06), h0 + 1.18, zb + 0.60), (s * (hw - 0.06), h0 + 1.16, zb + 1.25),
                          (s * (hw - 0.06), h0 + 0.88, zb + 1.32)], [0.022] * 4, sides=6, tip=False)
        _beacon(p, s * (hw - 0.30), h0 + 0.24, 3.39, "Schild")
        _rect_lamp(p, "Ruecklicht", s * (hw - 0.40), s * (hw - 0.12), h0 + 1.06, zb - 0.02, zb + 0.08, front=False)
    _plate(p, h0 + 1.02, zb - 0.24, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, h0 + 0.85, zb, r, [wy, half - 2.35, half - 1.18])
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.010)


def make_truck_plow(name):
    """Winterdienst: gewölbtes Räumschild mit Rippen, Streuautomat mit Salz und Streuteller, gelbe Rundumleuchten."""
    length, width, zb, r, light_z = 8.0, 2.5, 1.0, 0.50, 0.88
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.85                                     # Platz für das Schild vorne
    wy = yf + 1.0
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 1.8, 2.80, light_z, beacon="Schild", wheel_y=wy, r=r)
    # Räumschild: gewölbt, oben nach vorn gerollt, zu einer Seite höher
    nx, nz = 14, 9
    outer, inner = [], []
    for j in range(nz + 1):
        t = j / nz
        ro, ri = [], []
        for i in range(nx + 1):
            u = 2 * i / nx - 1
            x = u * (hw + 0.20)
            hgt = 0.95 + 0.16 * u
            y = -half + 0.08 + 0.24 * math.sin(math.pi * (0.12 + 0.80 * t))
            ro.append((x, y, 0.10 + t * hgt))
            ri.append((x, y + 0.045, 0.10 + t * hgt))
        outer.append(ro)
        inner.append(ri)
    p.sheet("Akzent", outer, up_hint=Vector((0, -1, 0)))
    p.sheet("Akzent", inner, up_hint=Vector((0, 1, 0)))
    for s, i in ((-1, 0), (1, nx)):
        p.sheet("Akzent", [[row[i] for row in outer], [row[i] for row in inner]], up_hint=Vector((s, 0, 0)))
    p.sheet("Metall", [outer[-1], inner[-1]])
    for k in range(9):                                                                # Rippen hinten
        i = 1 + int(k * 1.5)
        pts = [inner[j][i] for j in range(nz + 1)]
        p.tube("Akzent", pts, [0.03] * len(pts), sides=4, smooth=False, tip=False)
    p.tube("Metall", inner[3], [0.045] * (nx + 1), sides=6, tip=False)
    p.box("Reifen", -(hw + 0.20), -half + 0.13, 0.02, hw + 0.20, -half + 0.19, 0.14)    # Gummileiste
    for i in range(0, nx, 2):                                                         # Warnfelder oben
        a = [Vector(outer[nz - 1][i]), Vector(outer[nz - 1][i + 1]), Vector(outer[nz][i + 1]), Vector(outer[nz][i])]
        p.polygon("Reifen", [tuple(v + Vector((0, -0.006, 0.0))) for v in a], up_hint=Vector((0, -1, 0)))
    for s in (-1, 1):                                                                 # Schubrahmen, Hydraulik, Begrenzungsstäbe
        p.rod("Metall", (s * 0.75, -half + 0.32, 0.40), (s * 0.45, yf + 0.10, 0.62), 0.055, segments=8)
        p.rod("Metall", (s * 0.95, -half + 0.34, 0.62), (s * 0.55, yf + 0.06, 0.74), 0.035, segments=8)
        p.rod("Reifen", (s * 0.75, -half + 0.52, 0.67), (s * 0.55, yf + 0.06, 0.74), 0.05, segments=8)
        x = s * (hw + 0.12)
        z = 1.04 + 0.15 * s
        for k in range(5):
            p.rod("Wand" if k % 2 == 0 else "Ruecklicht", (x, -half + 0.30, z + k * 0.13), (x, -half + 0.30, z + (k + 1) * 0.13), 0.016, segments=6)
        p.tube("Reifen", [(s * 0.62, yf - 0.04, 1.02), (s * 0.62, yf - 0.16, 1.40)], [0.02, 0.02], sides=5, tip=False)      # Zusatzscheinwerfer
        _rect_lamp(p, "Leuchte", s * 0.50, s * 0.74, yf - 0.17, 1.38, 1.50)
    p.box("Metall", -0.80, yf - 0.02, 0.52, 0.80, yf + 0.12, 0.80)
    # Streuautomat: Trichter mit Rahmen, Plane/Gitter, Salz, Förderschnecke, Streuteller
    k0, k1 = y1 + 0.14, half - 0.55
    p.box("Reifen", -(hw - 0.10), k0, zb - 0.02, hw - 0.10, k1 + 0.10, zb + 0.10)
    zt = 2.42
    for (s, sgn) in ((-1, -1), (1, 1)):
        q = [(s * 0.32, k0 + 0.25, zb + 0.14), (s * 0.32, k1 - 0.25, zb + 0.14), (s * (hw - 0.10), k1, zt - 0.35), (s * (hw - 0.10), k0, zt - 0.35)]
        p.polygon("Kasten", q, up_hint=Vector((s, 0, -0.5)))
        q2 = [(s * (hw - 0.10), k0, zt - 0.35), (s * (hw - 0.10), k1, zt - 0.35), (s * (hw - 0.10), k1, zt), (s * (hw - 0.10), k0, zt)]
        p.polygon("Kasten", q2, up_hint=Vector((s, 0, 0)))
        for k in range(6):                                                            # Spanten
            y = k0 + 0.10 + k * (k1 - k0 - 0.20) / 5
            t = 0.0 if 0 < k < 5 else 0.0
            p.tube("Kasten", [(s * (0.42 + t), y, zb + 0.14), (s * (hw - 0.08), y, zt - 0.36), (s * (hw - 0.08), y, zt)], [0.035] * 3, sides=4, smooth=False, tip=False)
        a, b = sorted((s * (hw - 0.13), s * (hw - 0.03)))
        p.box("Kasten", a, k0 - 0.03, zt - 0.02, b, k1 + 0.03, zt + 0.07)
        a, b = sorted((s * (hw - 0.105), s * (hw - 0.085)))
        p.box("Akzent", a, k0 + 0.16, zt - 0.27, b, k1 - 0.16, zt - 0.08)
    for y, dy in ((k0, -1), (k1, 1)):
        q = [(-0.32, y - dy * 0.25, zb + 0.14), (0.32, y - dy * 0.25, zb + 0.14), (hw - 0.10, y, zt - 0.35), (hw - 0.10, y, zt), (-(hw - 0.10), y, zt), (-(hw - 0.10), y, zt - 0.35)]
        p.polygon("Kasten", q, up_hint=Vector((0, dy, -0.2)))
        a, b = sorted((y - 0.03, y + 0.05))
        p.box("Kasten", -(hw - 0.10), a, zt - 0.02, hw - 0.10, b, zt + 0.07)
    rows = []                                                                         # Salzhaufen im Trichter
    for a in range(9):
        rows.append([((b / 4 - 1) * (hw - 0.14), k0 + 0.03 + (k1 - k0 - 0.06) * a / 8,
                      zt - 0.12 + 0.20 * math.sin(math.pi * a / 8) * (1 - (b / 4 - 1) ** 2) + 0.02 * math.sin(a * 3.1 + b * 1.7)) for b in range(9)])
    p.sheet("Wand", rows)
    for k in range(5):
        y = k0 + 0.3 + k * (k1 - k0 - 0.6) / 4
        p.box("Metall", -(hw - 0.10), y - 0.02, zt + 0.04, hw - 0.10, y + 0.02, zt + 0.07)
    p.box("Metall", -0.22, k1 - 0.02, zb - 0.02, 0.22, k1 + 0.28, zb + 0.55)             # Auswurf und Streuteller
    p.prism("Metall", [(k1 + 0.05, zb - 0.02), (k1 + 0.28, zb - 0.02), (k1 + 0.42, zb - 0.45), (k1 + 0.26, zb - 0.45)], "x", -0.14, 0.14)
    p.cyl("Metall", zb - 0.56, zb - 0.53, 0.32, 0.32, segments=20, y=k1 + 0.32)
    for k in range(6):
        a = math.pi * k / 3
        p.box_m("Metall", Matrix.Translation((0.17 * math.cos(a), k1 + 0.32 + 0.17 * math.sin(a), zb - 0.505)) @ Matrix.Rotation(a, 4, "Z"), 0.26, 0.012, 0.05)
    p.box("Reifen", -(hw - 0.08), k1 + 0.02, zb - 0.26, hw - 0.08, k1 + 0.14, zb - 0.02)
    _rear_lights(p, hw - 0.02, k1 + 0.14, zb - 0.14)
    for s in (-1, 1):
        _beacon(p, s * (hw - 0.28), k1 + 0.02, zt + 0.06, "Schild")
        for k in range(4):                                                            # Warntafel
            a, b = sorted((s * (hw - 0.12), s * (hw - 0.42)))
            p.box("Wand" if k % 2 == 0 else "Ruecklicht", a, k1 + 0.055, 1.55 + k * 0.12, b, k1 + 0.075, 1.67 + k * 0.12)
    _plate(p, k1 + 0.14, zb - 0.36, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, half - 0.42, zb, r, [wy, half - 1.55])
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.010)


def make_truck_fire(name):
    """Löschfahrzeug: Mannschaftskabine, Aufbau mit Rollläden, Pumpenstand, Leiter und Haspel, Blaulicht (aus)."""
    length, width, zb, r, light_z = 8.2, 2.5, 1.0, 0.50, 0.88
    half, hw = length / 2, width / 2
    p = Piece(name)
    yf = -half + 0.12
    wy = yf + 1.05
    top = 2.85
    y1 = _truck_cab(p, yf, hw - 0.05, zb, 2.6, top, light_z, crew=True, wheel_y=wy, r=r)
    _lightbar(p, yf + 0.62, top + 0.045, hw - 0.28, length=0.30)
    k0, k1 = y1 + 0.08, half - 0.08
    zt = 3.05
    _box_body(p, k0, k1, hw - 0.02, zb - 0.30, zt, snow=False)
    n = 3
    ln = (k1 - k0 - 0.20) / n
    for s in (-1, 1):
        x = hw - 0.02
        for k in range(n):
            y0 = k0 + 0.10 + k * ln + 0.05
            y2 = y0 + ln - 0.10
            a, b = sorted((s * (x - 0.02), s * (x + 0.010)))
            z0 = zb + 0.42 if y0 < (half - 1.9) + r + 0.2 and y2 > (half - 1.9) - r - 0.2 else zb - 0.02
            p.box("Metall", a, y0 - 0.035, z0 - 0.035, b, y2 + 0.035, 2.825)             # Rahmen
            a, b = sorted((s * (x - 0.02), s * (x + 0.014)))
            m = int((2.79 - z0) / 0.085)
            for q in range(m):                                                        # Lamellen
                za = z0 + q * (2.79 - z0) / m
                p.box("Laden", a, y0, za + 0.005, b, y2, za + (2.79 - z0) / m - 0.005)
            a, b = sorted((s * (x + 0.010), s * (x + 0.034)))
            p.box("Reifen", a, y0 + 0.06, z0 + 0.03, b, y2 - 0.06, z0 + 0.065)           # Griffstange
        a, b = sorted((s * (x - 0.02), s * (x + 0.006)))
        p.box("Akzent", a, k0 + 0.03, 2.88, b, k1 - 0.03, 2.95)
        _band(p, "Akzent", lambda q, z: hw - 0.05, yf + 0.34, y1 - 0.08, 1.24, 1.46, n=4, out=0.006, nz=1)
        a, b = sorted((s * (x - 0.05), s * (x + 0.04)))
        for y in (k0 + 0.05, k1 - 0.05):
            p.box("Reifen", a, y - 0.03, zb - 0.30, sorted((s * x, s * (x + 0.012)))[1], y + 0.03, 2.86)
        for y in (k0 + 0.10, k1 - 0.30):                                              # Eckblaulichter
            a, b = sorted((s * (hw - 0.30), s * (hw - 0.12)))
            p.box("Reifen", a - 0.01, y - 0.01, zt - 0.01, b + 0.01, y + 0.21, zt + 0.045)
            p.prism("Tuer", [(y, zt + 0.045), (y + 0.20, zt + 0.045), (y + 0.17, zt + 0.15), (y + 0.03, zt + 0.15)], "x", a, b)
        p.tube("Metall", [(s * (hw - 0.10), k0 + 0.45, zt), (s * (hw - 0.10), k0 + 0.45, zt + 0.14), (s * (hw - 0.10), k1 - 0.45, zt + 0.14),
                          (s * (hw - 0.10), k1 - 0.45, zt)], [0.018] * 4, sides=6, tip=False)              # Dachreling
    p.box("Metall", -(hw - 0.14), k0 + 0.10, zt + 0.018, hw - 0.14, k1 - 0.10, zt + 0.035)                # begehbares Dach
    # Steckleiter (zwei Teile übereinander), Halter, Haspel, Dachkasten, Wasserwerfer
    for lay_, dx in ((0, 0.0), (1, 0.06)):
        z = zt + 0.20 + lay_ * 0.10
        x0, x1 = -0.92 + dx, -0.36 + dx
        a, b = k0 - 1.15 + lay_ * 0.35, k1 - 0.25
        for x in (x0, x1):
            p.box("Metall", x - 0.022, a, z, x + 0.022, b, z + 0.065)
        for q in range(int((b - a) / 0.28)):
            p.rod("Metall", (x0, a + 0.12 + q * 0.28, z + 0.032), (x1, a + 0.12 + q * 0.28, z + 0.032), 0.014, segments=6)
    for y in (k0 + 0.45, k1 - 0.70):
        p.box("Reifen", -1.0, y - 0.03, zt + 0.02, -0.22, y + 0.03, zt + 0.20)
    p.box("Lack", 0.10, k0 + 0.30, zt + 0.02, 0.92, k0 + 1.45, zt + 0.32)
    p.box("Metall", 0.10, k0 + 0.86, zt + 0.10, 0.93, k0 + 0.90, zt + 0.325)
    yh = k1 - 0.75
    for x in (0.18, 0.86):
        p.rod("Metall", (x - 0.012, yh, zt + 0.32), (x + 0.012, yh, zt + 0.32), 0.28, segments=22, smooth=False)
        p.box("Metall", x - 0.02, yh - 0.05, zt, x + 0.02, yh + 0.05, zt + 0.30)
    for q in range(7):
        x = 0.24 + q * 0.093
        ring = [(x, yh + 0.20 * math.cos(2 * math.pi * k / 16), zt + 0.32 + 0.20 * math.sin(2 * math.pi * k / 16)) for k in range(17)]
        p.tube("Lack", ring, [0.046] * 17, sides=5, tip=False)                          # roter Schlauch
    p.cyl("Metall", zt, zt + 0.22, 0.07, 0.05, segments=12, x=0.30, y=k0 + 1.80)          # Wasserwerfer
    p.rod("Metall", (0.30, k0 + 1.95, zt + 0.24), (0.30, k0 + 1.30, zt + 0.42), 0.055, 0.035, segments=12)
    # Heck: Pumpenstand hinter Rollladen, Warnschraffur, Leiter, Anhängerkupplung
    p.box("Metall", -(hw - 0.42), k1 - 0.02, zb + 0.32, hw - 0.42, k1 + 0.010, 2.76)
    m = 18
    for q in range(m):
        za = zb + 0.36 + q * (2.72 - zb - 0.36) / m
        p.box("Laden", -(hw - 0.46), k1 - 0.02, za + 0.005, hw - 0.46, k1 + 0.016, za + (2.72 - zb - 0.36) / m - 0.005)
    for s in (-1, 1):
        for k in range(8):
            a, b = sorted((s * (hw - 0.07), s * (hw - 0.38)))
            z = zb + 0.36 + k * 0.28
            p.box("Akzent" if k % 2 == 0 else "Ruecklicht", a, k1 - 0.01, z, b, k1 + 0.010, z + 0.28)
        _rect_lamp(p, "Ruecklicht", s * (hw - 0.36), s * (hw - 0.10), k1, 2.72, 2.82, front=False)
    for x in (0.52, 0.86):
        p.rod("Metall", (x, k1 + 0.09, zb + 0.20), (x, k1 + 0.09, zt + 0.16), 0.018, segments=6)
    for q in range(8):
        p.rod("Metall", (0.52, k1 + 0.09, zb + 0.35 + q * 0.25), (0.86, k1 + 0.09, zb + 0.35 + q * 0.25), 0.014, segments=6)
    p.box("Reifen", -(hw - 0.06), k1 - 0.05, zb - 0.32, hw - 0.06, k1 + 0.07, zb + 0.10)
    _rear_lights(p, hw - 0.02, k1 + 0.07, zb - 0.08)
    _plate(p, k1 + 0.07, zb - 0.20, front=False)
    _chassis(p, hw - 0.05, yf + 0.3, k1, zb, r, [wy, half - 1.9], tank=False)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.008)


# ===========================================================================
# Stadtbus
# ===========================================================================
def make_bus(name):
    """Niederflurbus: gewölbte Frontscheibe bis um die Ecken, dunkles Fensterband, zwei Doppeltüren, Zielanzeige, Dachaufbau."""
    length, width, zb, r, light_z = 10.0, 2.45, 0.36, 0.50, 0.78
    half, hw = length / 2, width / 2
    wf, wr = -2.72, 2.75
    p = Piece(name)
    rows = [(0.30, 0.03), (0.42, 0.006), (0.62, 0.0), (0.95, 0.0), (1.06, 0.0), (1.80, 0.0), (2.50, 0.0), (2.58, 0.0), (2.72, 0.012),
            (2.84, 0.045), (2.92, 0.11), (2.955, 0.21)]
    # Bänder: 0,1 Schürze | 2 Zierband | 3 Lack | 4,5 Scheiben | 6 dunkle Leiste | 7.. Dachrundung
    posts = [-3.52, -2.10, -0.18, 1.33, 2.55, 3.75]
    ex = [-half + 0.42, half - 0.42]
    for y in posts:
        ex += [y - 0.035, y + 0.035]
    rake = lambda z: 0.0 if z < 1.0 else 0.10 * ((z - 1.0) / 1.95) ** 1.5
    hull = _Hull(-half, half, hw, rows, front=(0.42, 0.34), rear=(0.24, 0.20), rake_f=rake, rake_r=lambda z: rake(z) * 0.5, extra=ex,
                 arches=[(wf, r + 0.08, r), (wr, r + 0.08, r)], crown=0.03, step=0.7)

    def side(y, j):
        if j in (4, 5):
            if any(abs(y - q) < 0.035 for q in posts) or y > half - 0.42:
                return "Reifen" if y < half - 0.42 else "Lack"
            return "Glas"
        if j == 6:
            return "Reifen" if y < half - 0.42 else "Lack"
        return "Akzent" if j == 2 else "Lack"

    def cap(front, j):
        if front:
            return "Glas" if j in (4, 5) else ("Reifen" if j in (6, 7) else ("Akzent" if j == 2 else "Lack"))
        return "Akzent" if j == 2 else "Lack"
    hull.build(p, side, cap)
    fy, ry = hull.front_y, hull.rear_y
    # Schnee vor und hinter dem Dachaufbau
    hull.snow_cap(p, -half + 0.45, 0.10, margin=0.10)
    hull.snow_cap(p, 2.75, half - 0.35, margin=0.10)
    for s in (-1, 1):                                                                 # Klappfenster, Wartungsklappen
        a, b = sorted((s * (hw - 0.004), s * (hw + 0.006)))
        for (y0, y1) in ((-2.0, -0.28), (1.43, 2.45), (2.65, 3.65)):
            if s < 0 and y0 < -1:
                y0 = -2.0
            p.box("Reifen", a, y0 + 0.05, 2.10, b, y1 - 0.05, 2.13)
        for (y0, y1) in ((-1.95, -1.1), (3.55, 4.45)):
            for yy in (y0, y1):
                p.tube("Reifen", [(s * (hw - 0.001), yy, 0.45), (s * (hw - 0.001), yy, 0.92)], [0.006] * 2, sides=4, smooth=False, tip=False)
        for k in range(5):
            p.box("Reifen", a, 3.65, 0.66 + k * 0.05, b, 4.35, 0.685 + k * 0.05)
        for y in (-1.4, 0.4, 4.6):
            p.box("Schild", a, y - 0.04, 0.50, sorted((s * hw, s * (hw + 0.014)))[1], y + 0.04, 0.535)
    # Türen rechts (Fahrtrichtung -Y: rechts = -X): Rahmen, Flügel mit Glas, Griffstangen
    for (y0, y1) in ((-4.55, -3.65), (-0.05, 1.20)):
        x0, x1 = -(hw + 0.024), -(hw - 0.06)
        p.box("Reifen", x0 + 0.006, y0 - 0.05, 0.38, x1, y1 + 0.05, 2.58)
        ym = 0.5 * (y0 + y1)
        for (a, b) in ((y0, ym - 0.012), (ym + 0.012, y1)):
            p.box("Lack", x0, a, 0.44, x1, b, 0.62)
            p.box("Glas", x0 - 0.002, a + 0.035, 0.66, x1, b - 0.035, 2.48)
            p.box("Metall", x0 - 0.012, (b - 0.055) if b < ym else (a + 0.035), 0.95, x0 + 0.01, (b - 0.035) if b < ym else (a + 0.055), 2.05)
    # Front: Zielanzeige hinter Glas, Wischer, Scheinwerfer, Stoßfänger, Zeichen
    _fpatch(p, "Reifen", fy, -1, -0.98, 0.98, 2.53, 2.80, out=0.006, nx=10)
    _fpatch(p, "Schild", fy, -1, -0.80, 0.80, 2.57, 2.76, out=0.014, nx=8, nz=1)
    for (xa, xb) in ((-0.85, -0.10), (0.85, 0.10)):
        _wiper(p, (xa, fy(xa, 1.12) - 0.02, 1.10), (xb, fy(xb, 1.45) - 0.02, 1.42))
    p.tube("Reifen", [(0, fy(0, 1.06) - 0.004, 1.05), (0, fy(0, 2.5) - 0.004, 2.52)], [0.010, 0.010], sides=4, tip=False)
    for s in (-1, 1):
        _fpatch(p, "Reifen", fy, -1, s * (hw - 0.56), s * (hw - 0.06), light_z - 0.10, light_z + 0.10, out=0.006, nx=8)
        for (u0, u1) in ((0.52, 0.36), (0.33, 0.19)):
            _fpatch(p, "Leuchte", fy, -1, s * (hw - u0), s * (hw - u1), light_z - 0.06, light_z + 0.07, out=0.018, nx=4, nz=1)
        _fpatch(p, "Leuchte", fy, -1, s * (hw - 0.53), s * (hw - 0.09), light_z - 0.092, light_z - 0.075, out=0.014, nx=6, nz=1)
        _fpatch(p, "Reifen", ry, 1, s * (hw - 0.26), s * (hw - 0.06), 0.72, 1.40, out=0.006, nx=4)
        for (z0, z1, ro) in ((1.12, 1.36, "Ruecklicht"), (1.00, 1.09, "Schild"), (0.89, 0.97, "Wand"), (0.75, 0.86, "Ruecklicht")):
            _fpatch(p, ro, ry, 1, s * (hw - 0.24), s * (hw - 0.09), z0, z1, out=0.018, nx=3, nz=1)
        # Spiegel an Armen von oben ("Hasenohren")
        p.tube("Reifen", [(s * (hw - 0.20), -half + 0.18, 2.74), (s * (hw + 0.10), -half - 0.05, 2.72), (s * (hw + 0.16), -half - 0.10, 2.50)], [0.022] * 3, sides=6, tip=False)
        a, b = sorted((s * (hw + 0.07), s * (hw + 0.25)))
        p.box("Reifen", a, -half - 0.14, 2.08, b, -half - 0.05, 2.52)
        p.box("Glas", a + 0.012, -half - 0.05, 2.10, b - 0.012, -half - 0.043, 2.50)
    _fpatch(p, "Reifen", fy, -1, -hw + 0.03, hw - 0.03, 0.33, 0.52, out=0.022, nx=16, nz=2)
    y = fy(0, 0.80)
    p.rod("Metall", (0, y + 0.01, 0.80), (0, y - 0.03, 0.80), 0.09, 0.08, segments=22, smooth=False)
    _plate(p, fy(0.2, 0.44) - 0.028, 0.45, front=True)
    # Heck: Scheibe, Liniennummer, Motorklappe mit Lamellen
    _fpatch(p, "Reifen", ry, 1, -0.98, 0.98, 1.62, 2.50, out=0.004, nx=6)
    _fpatch(p, "Glas", ry, 1, -0.94, 0.94, 1.66, 2.46, out=0.010, nx=6)
    _fpatch(p, "Schild", ry, 1, -0.32, 0.32, 2.24, 2.40, out=0.018, nx=2, nz=1)
    for k in range(6):
        _fpatch(p, "Reifen", ry, 1, -0.75, 0.75, 1.00 + k * 0.07, 1.035 + k * 0.07, out=0.006, nx=4, nz=1)
    _fpatch(p, "Reifen", ry, 1, -hw + 0.04, hw - 0.04, 0.33, 0.54, out=0.030, nx=10, nz=1)
    _plate(p, ry(0.2, 0.72) + 0.010, 0.72, front=False)
    # Dachaufbau: Klima- und Batteriekasten mit gerundeter Verkleidung, Lüfter, Luken
    ac = _Hull(0.35, 2.55, 0.86, [(2.95, 0.0), (3.10, 0.01), (3.18, 0.05), (3.215, 0.14)], front=(0.18, 0.18), rear=(0.18, 0.18), crown=0.02,
               rake_f=lambda z: (z - 2.95) * 0.6, rake_r=lambda z: (z - 2.95) * 0.6)
    ac.build(p, lambda y, j: "Lack", lambda f_, j: "Lack", roof_role="Lack")
    for y in (0.85, 1.45, 2.05):
        p.cyl("Reifen", 3.21, 3.245, 0.23, 0.23, segments=20, y=y)
        p.cyl("Metall", 3.245, 3.252, 0.07, 0.07, segments=12, y=y)
        for k in range(4):
            a = math.pi * k / 4
            p.box_m("Metall", Matrix.Translation((0, y, 3.249)) @ Matrix.Rotation(a, 4, "Z"), 0.42, 0.012, 0.010)
    for y in (-3.4, -1.3):
        p.box("Wand", -0.36, y - 0.36, 2.96, 0.36, y + 0.36, 3.045)
    for y in (wf, wr):
        p.box("Reifen", -(hw - 0.42), y - r - 0.09, 0.25, hw - 0.42, y + r + 0.09, 1.0)
        for s in (-1, 1):
            rows2 = [[(x, y + (r + 0.09) * math.cos(a), r + (r + 0.09) * math.sin(a)) for x in (s * (hw - 0.42), s * (hw - 0.03))]
                     for a in [math.pi * k / 14 for k in range(15)]]
            for q0, q1 in zip(rows2, rows2[1:]):
                p.polygon("Reifen", [q0[0], q0[1], q1[1], q1[0]], up_hint=Vector((0, y - q0[0][1], r - q0[0][2] - 0.01)))
    p.box("Reifen", -(hw - 0.12), -half + 0.4, 0.24, hw - 0.12, half - 0.3, 0.33)
    _axle(p, hw, wf, r, 0.3, "steel", inset=0.045)
    _axle(p, hw, wr, r, 0.3, "steel", inset=0.045)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.008)


# ===========================================================================
# Die Modelle (das Spiel sucht sie über den Namen, siehe src/game/VehicleCatalog.cpp)
# ===========================================================================
_SEDAN = dict(top=[(-2.35, 0.76), (-2.10, 0.83), (-1.45, 0.90), (-0.92, 0.94), (0.60, 0.955), (1.66, 0.985), (2.15, 0.985), (2.35, 0.95)],
              glass=(-0.92, -0.18, 0.86, 1.66, 0.94, 1.40))
_WAGON = dict(top=[(-2.375, 0.76), (-2.12, 0.83), (-1.47, 0.90), (-0.94, 0.94), (0.60, 0.955), (2.26, 0.985), (2.375, 0.97)],
              glass=(-0.94, -0.20, 1.86, 2.27, 0.94, 1.42))

# Kleinwagen: kurz und rund, Rundscheinwerfer, Stahlfelgen
make_car("car_small", 3.70, 1.68, 0.27, 0.30, -1.18, 1.20,
         [(-1.85, 0.80), (-1.62, 0.87), (-1.15, 0.92), (-0.72, 0.95), (0.60, 0.96), (1.72, 0.98), (1.85, 0.95)],
         (-0.72, -0.12, 1.22, 1.70, 0.95, 1.45), 0.68, 0.78, pillars=(0.55,), windows=(-0.72, 1.36), lamps="round", wheel="steel", hatch=True,
         crown=0.08, rx=0.36, ry=0.34, end_round=0.13, bow=0.10, c_frame=0.14, doors=[-0.55, 0.55])
# Kompaktwagen (Fließheck)
make_car("car_compact", 4.25, 1.78, 0.28, 0.32, -1.32, 1.32,
         [(-2.125, 0.77), (-1.90, 0.84), (-1.30, 0.91), (-0.80, 0.95), (0.60, 0.965), (1.96, 1.00), (2.125, 0.97)],
         (-0.80, -0.12, 1.40, 1.97, 0.95, 1.44), 0.68, 0.82, pillars=(0.38,), windows=(-0.80, 1.56), rear_lamps="rect", hatch=True, c_frame=0.13)
make_car("car_sedan", 4.70, 1.82, 0.28, 0.33, -1.42, 1.42, light_z=0.68, tail_z=0.83, pillars=(0.38,), wheel="multi", exhaust=2, **_SEDAN)
make_car("car_wagon", 4.75, 1.82, 0.28, 0.33, -1.44, 1.44, light_z=0.68, tail_z=0.86, pillars=(0.38, 1.28), windows=(-0.94, 2.02), rails=True,
         rear_lamps="rect", hatch=True, c_frame=0.10, doors=[-0.78, 0.38, 1.02], **_WAGON)
# SUV: hoch, Kunststoff-Radläufe, Reling
make_car("car_suv", 4.65, 1.90, 0.40, 0.38, -1.40, 1.40,
         [(-2.325, 0.96), (-2.08, 1.03), (-1.45, 1.09), (-0.92, 1.13), (0.60, 1.145), (2.18, 1.17), (2.325, 1.14)],
         (-0.92, -0.24, 1.78, 2.19, 1.13, 1.68), 0.86, 1.00, pillars=(0.40, 1.26), windows=(-0.92, 1.94), rails=True, cladding=True,
         wheel_w=0.25, wheel="alloy", hatch=True, exhaust=2, end_round=0.12, crease=0.60, c_frame=0.10, doors=[-0.76, 0.40, 0.96])
# Großraum-Kleinbus: kurze Nase, hohes Dach, viele Fenster
make_car("van_minibus", 4.95, 1.92, 0.30, 0.34, -1.62, 1.55,
         [(-2.475, 0.88), (-2.25, 0.96), (-1.76, 1.05), (0.60, 1.06), (2.40, 1.07), (2.475, 1.04)],
         (-1.76, -0.98, 2.22, 2.40, 1.05, 1.86), 0.76, 1.00, pillars=(-0.42, 0.62, 1.52), windows=(-1.76, 2.24), rx=0.28, ry=0.24, tumble=0.12,
         wheel="multi", wheel_w=0.24, hatch=True, rear_lamps="tall", lid=0.70, a_frame=0.10, c_frame=0.08, crown=0.05, lean=0.05,
         doors=[-1.42, -0.42, 0.62], handles=[-0.66, -0.34])
make_car("car_taxi", 4.70, 1.82, 0.28, 0.33, -1.42, 1.42, light_z=0.68, tail_z=0.83, pillars=(0.38,), extras=_taxi_extras,
         antenna=False, **_SEDAN)
make_car("car_police", 4.75, 1.82, 0.28, 0.33, -1.44, 1.44, light_z=0.68, tail_z=0.86, pillars=(0.38, 1.28), windows=(-0.94, 2.02),
         rear_lamps="rect", hatch=True, c_frame=0.10, doors=[-0.78, 0.38, 1.02], extras=_police_extras, antenna=False, **_WAGON)
# Sportwagen: flach, breit, große Räder, Heckflügel
make_car("car_sports", 4.40, 1.94, 0.20, 0.34, -1.25, 1.32,
         [(-2.20, 0.56), (-1.95, 0.63), (-1.30, 0.76), (-0.72, 0.81), (0.50, 0.84), (1.20, 0.90), (1.90, 0.88), (2.20, 0.82)],
         (-0.72, 0.10, 0.70, 1.72, 0.82, 1.17), 0.56, 0.72, rx=0.40, ry=0.40, tumble=0.22, gin=0.07, wheel="sport", wheel_w=0.27,
         lamps="slim", grille="slim", extras=_sport_extras, antenna=False, exhaust=2, flare=0.045, end_round=0.12, bow=0.14,
         crease=0.66, lean=0.22, a_frame=0.06, c_frame=0.16, windows=(-0.72, 1.30), doors=[-0.50, 0.62], lid=0.50)
# Luxuslimousine: lang, Chromgrill, Chromleisten
make_car("car_luxury", 5.20, 1.92, 0.30, 0.36, -1.62, 1.62,
         [(-2.60, 0.86), (-2.38, 0.92), (-1.70, 0.98), (-1.06, 1.00), (0.80, 1.01), (1.86, 1.02), (2.38, 1.00), (2.60, 0.96)],
         (-1.06, -0.30, 1.00, 1.86, 1.00, 1.48), 0.72, 0.84, pillars=(0.45,), rx=0.30, ry=0.24, trim="Metall", grille="chrome",
         wheel="multi", wheel_w=0.24, exhaust=2, crown=0.05, crease=0.70, rear_lamps="slim")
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
