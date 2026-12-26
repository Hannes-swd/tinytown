# TinyTown – Nahverkehr: Straßenbahn, E-Lok, Personenwagen und ihre Schiebetüren.
#
# Wird von make_kit.py mit exec() geladen (nach vehicle_shapes.py/vehicle_kit.py) und nutzt deren Baukasten.
# Gleiche Regeln wie die Fahrzeuge: X quer, Z oben, VORNE = -Y, Ursprung = Mitte unten.
# Der Wagenkasten ist eine Hülle (_Hull), Fenster sind Flächen davon. Rollen wie bei den Fahrzeugen.
# Länge/Breite stehen auch in src/game/VehicleCatalog.cpp. Türlagen: siehe make_slide_doors unten.


def _roof_box(p, y0, y1, hw, z0, z1, role_name="Metall", grill=True):
    """Gerätekasten auf dem Dach mit gerundeten Kanten und Lüftungsschlitzen."""
    b = _Hull(y0, y1, hw, [(z0, 0.0), (z1 - 0.10, 0.0), (z1 - 0.03, 0.03), (z1, 0.09)], front=(0.10, 0.10), rear=(0.10, 0.10), crown=0.015)
    b.build(p, lambda y, j: role_name, lambda f, j: role_name, roof_role=role_name)
    b.snow_cap(p, y0 + 0.12, y1 - 0.12, h=0.02, margin=0.14)
    if grill:
        n = int((y1 - y0 - 0.4) / 0.12)
        for s in (-1, 1):
            for k in range(n):
                a, c = sorted((s * (hw - 0.01), s * (hw + 0.006)))
                p.box("Reifen", a, y0 + 0.2 + k * 0.12, z0 + 0.06, c, y0 + 0.26 + k * 0.12, z1 - 0.12)


def _pantograph(p, y, z, top, d=1):
    """Einholm-Stromabnehmer: Grundrahmen auf Isolatoren, Unter- und Oberarm, Wippe mit Schleifleisten und Hörnern."""
    for sx in (-0.45, 0.45):
        for sy in (-0.45, 0.45):
            p.cyl("Ruecklicht", z, z + 0.10, 0.05, 0.04, segments=10, x=sx, y=y + sy)
        p.box("Metall", sx - 0.025, y - 0.55, z + 0.10, sx + 0.025, y + 0.55, z + 0.15)
    for sy in (-0.5, 0.5):
        p.box("Metall", -0.47, y + sy - 0.025, z + 0.10, 0.47, y + sy + 0.025, z + 0.15)
    h = top - z - 0.15
    knee = (0.0, y + d * 0.75, z + 0.15 + h * 0.48)
    head = (0.0, y - d * 0.10, top - 0.06)
    p.rod("Metall", (0.0, y - d * 0.40, z + 0.16), knee, 0.045, 0.035, segments=8)
    p.rod("Metall", (0.16, y - d * 0.30, z + 0.16), (0.03, knee[1] - d * 0.05, knee[2] - 0.05), 0.016, segments=6)
    for s in (-1, 1):
        p.rod("Metall", knee, (s * 0.30, head[1], head[2]), 0.026, 0.018, segments=6)
    p.rod("Metall", (-0.09, knee[1], knee[2]), (0.09, knee[1], knee[2]), 0.05, segments=10)
    for o in (-0.13, 0.13):                                      # Schleifleisten mit nach unten gebogenen Hörnern
        yy = head[1] + o
        p.tube("Metall", [(-0.92, yy, top - 0.16), (-0.80, yy, top - 0.05), (-0.62, yy, top), (0.62, yy, top), (0.80, yy, top - 0.05),
                          (0.92, yy, top - 0.16)], [0.018] * 6, sides=6, tip=False)
        p.box("Reifen", -0.60, yy - 0.025, top, 0.60, yy + 0.025, top + 0.022)
    for s in (-1, 1):
        p.rod("Metall", (s * 0.30, head[1] - 0.13, head[2] + 0.03), (s * 0.30, head[1] + 0.13, head[2] + 0.03), 0.016, segments=5)


def _rail_wheel(p, s, y, r, x_in=0.70, w=0.12):
    """Eisenbahnrad mit Spurkranz innen, gewölbter Scheibe und Achslager."""
    p.rod("Metall", (s * x_in, y, r), (s * (x_in + 0.03), y, r), r + 0.025, segments=24, smooth=False)
    _disc(p, "Metall", s, y, r, [(x_in + 0.03, r), (x_in + w, r - 0.008), (x_in + w, r * 0.84)], segments=24)
    _disc(p, "Reifen", s, y, r, [(x_in + w, r * 0.84), (x_in + w - 0.05, r * 0.70), (x_in + w - 0.05, r * 0.42), (x_in + w + 0.01, r * 0.30),
                                 (x_in + w + 0.01, 0.0)], segments=24)


def _bogie(p, hw, yc, r=0.45, base=0.95):
    """Drehgestell: geschweifter Langträger, Schraubenfedern, Achslager, Bremsen, zwei Radsätze."""
    for s in (-1, 1):
        x = s * (hw - 0.40)
        a, b = sorted((x - s * 0.06, x + s * 0.06))
        z = r + 0.10
        p.prism("Reifen", [(yc - base - 0.32, z + 0.06), (yc - base - 0.32, z + 0.20), (yc - 0.45, z + 0.20), (yc - 0.32, z + 0.10), (yc + 0.32, z + 0.10),
                           (yc + 0.45, z + 0.20), (yc + base + 0.32, z + 0.20), (yc + base + 0.32, z + 0.06), (yc + 0.50, z + 0.04),
                           (yc + 0.34, z - 0.10), (yc - 0.34, z - 0.10), (yc - 0.50, z + 0.04)], "x", a, b)
        for y in (yc - base, yc + base):
            _rail_wheel(p, s, y, r)
            p.box("Reifen", min(a, b) - 0.02, y - 0.13, r - 0.13, max(a, b) + 0.03, y + 0.13, r + 0.13)                  # Achslager
            p.rod("Metall", (x + s * 0.09, y, r), (x + s * 0.115, y, r), 0.09, segments=14, smooth=False)
            for o in (-0.24, 0.24):
                for k in range(4):                                                                                   # Federn
                    p.cyl("Metall", r - 0.10 + k * 0.05, r - 0.075 + k * 0.05, 0.065, 0.065, segments=10, x=x, y=y + o)
        for o in (-0.17, 0.17):
            for k in range(5):
                p.cyl("Metall", r + 0.02 + k * 0.055, r + 0.05 + k * 0.055, 0.09, 0.09, segments=12, x=x + s * 0.02, y=yc + o)
    for y in (yc - base, yc + base):
        p.rod("Reifen", (-0.72, y, r), (0.72, y, r), 0.08, segments=10)
    p.box("Reifen", -(hw - 0.42), yc - 0.25, r - 0.05, hw - 0.42, yc + 0.25, r + 0.25)


def _buffers(p, d, y, z=1.0, tip=0.45):
    """Seitenpuffer mit Hülse und gewölbtem Teller, Schraubenkupplung, Bremsschläuche."""
    for s in (-1, 1):
        x = s * 0.88
        p.rod("Reifen", (x, y - d * 0.02, z), (x, y + d * tip * 0.55, z), 0.115, 0.10, segments=14)
        p.rod("Metall", (x, y + d * tip * 0.5, z), (x, y + d * (tip - 0.04), z), 0.06, segments=12)
        p.rod("Metall", (x, y + d * (tip - 0.05), z), (x, y + d * tip, z), 0.215, 0.20, segments=22, smooth=False)
        p.tube("Reifen", [(s * 0.34, y, z - 0.02), (s * 0.34, y + d * 0.16, z - 0.10), (s * 0.32, y + d * 0.20, z - 0.38), (s * 0.24, y + d * 0.12, z - 0.46)],
               [0.022] * 4, sides=6, tip=False)
    p.box("Metall", -0.05, min(y, y + d * 0.24), z - 0.06, 0.05, max(y, y + d * 0.24), z + 0.05)
    p.tube("Metall", [(0, y + d * 0.20, z + 0.02), (0, y + d * 0.27, z - 0.12), (0, y + d * 0.22, z - 0.34)], [0.028] * 3, sides=6, tip=False)


def make_tram(name):
    """Niederflur-Straßenbahn, Zweirichtungswagen: gewölbte Fronten, dunkles Fensterband, Doppeltüren rechts und links."""
    length, width, light_z = 14.0, 2.40, 0.80
    half, hw = length / 2, width / 2
    p = Piece(name)
    rows = [(0.24, 0.05), (0.32, 0.015), (0.44, 0.0), (0.98, 0.0), (1.08, 0.0), (1.80, 0.0), (2.52, 0.0), (2.64, 0.004), (2.82, 0.03),
            (2.96, 0.09), (3.04, 0.18), (3.07, 0.30)]
    # Bänder: 0 Schürzenkante | 1 Zierstreifen | 2 Brüstung | 3 Zierlinie | 4,5 Scheiben | 6 dunkle Leiste | 7.. Dachrundung
    posts = [-5.55, -4.42, -2.78, -1.80, -0.82, 0.82, 1.80, 2.78, 4.42, 5.55]
    ex = []
    for y in posts:
        ex += [y - 0.045, y + 0.045]
    rake = lambda z: 0.0 if z < 0.95 else 0.52 * ((z - 0.95) / 2.12) ** 1.35
    hull = _Hull(-half, half, hw, rows, front=(0.62, 0.85), rear=(0.62, 0.85), rake_f=rake, rake_r=rake, rake_len=1.7, extra=ex, crown=0.05, step=0.6)

    def side(y, j):
        if j in (4, 5):
            return "Reifen" if any(abs(y - q) < 0.045 for q in posts) else "Glas"
        return {1: "Akzent", 3: "Akzent", 6: "Reifen"}.get(j, "Lack")
    hull.build(p, side, lambda f, j: {1: "Akzent", 4: "Glas", 5: "Glas", 6: "Reifen", 7: "Reifen"}.get(j, "Lack"))
    hull.snow_cap(p, -half + 1.0, half - 1.0, margin=0.14)
    for s in (-1, 1):                                            # Klappfenster-Teilung, Wartungsklappen
        a, b = sorted((s * (hw - 0.004), s * (hw + 0.006)))
        for y0, y1 in zip(posts, posts[1:]):
            mid = 0.5 * (y0 + y1)
            if min(abs(mid - q) for q in (-3.6, 0.0, 3.6)) > 0.3:
                p.box("Reifen", a, y0 + 0.05, 2.14, b, y1 - 0.05, 2.17)
        for y in (-5.6, -2.0, 2.0, 5.2):
            p.box("Schild", a, y - 0.05, 0.58, sorted((s * hw, s * (hw + 0.012)))[1], y + 0.05, 0.62)
        for yc in (-3.6, 0.0, 3.6):                              # Türen: Rahmen, zwei Flügel, Griffe, Taster
            x0, x1 = sorted((s * (hw - 0.03), s * (hw + 0.010)))
            p.box("Reifen", x0, yc - 0.72, 0.30, x1, yc + 0.72, 2.60)
            for e in (-1, 1):
                ya, yb = sorted((yc + e * 0.012, yc + e * 0.67))
                x0, x1 = sorted((s * (hw - 0.03), s * (hw + 0.016)))
                p.box("Lack", x0, ya, 0.34, x1, yb, 0.56)
                x0, x1 = sorted((s * (hw - 0.03), s * (hw + 0.018)))
                p.box("Glas", x0, ya + 0.045, 0.60, x1, yb - 0.045, 2.50)
                x0, x1 = sorted((s * hw, s * (hw + 0.021)))
                p.box("Metall", x0, yc + e * 0.075 - 0.012, 0.95, x1, yc + e * 0.075 + 0.012, 1.85)
    for d, fy in ((-1, hull.front_y), (1, hull.rear_y)):
        _fpatch(p, "Schild", fy, d, -0.52, 0.52, 2.56, 2.74, out=0.014, nx=8, nz=1)                  # Linie/Ziel
        for s in (-1, 1):
            _fpatch(p, "Reifen", fy, d, s * 0.44, s * 1.02, light_z - 0.10, light_z + 0.11, out=0.006, nx=8)
            for (u0, u1) in ((0.49, 0.68), (0.72, 0.92)):
                _fpatch(p, "Leuchte" if d < 0 else "Ruecklicht", fy, d, s * u0, s * u1, light_z - 0.06, light_z + 0.075, out=0.018, nx=4, nz=1)
            p.tube("Reifen", [(s * (hw - 0.10), d * (half - 0.95), 2.42), (s * (hw + 0.16), d * (half - 0.72), 2.40)], [0.02, 0.018], sides=6, tip=False)
            a, b = sorted((s * (hw + 0.10), s * (hw + 0.24)))
            ya, yb = sorted((d * (half - 0.78), d * (half - 0.68)))
            p.box("Reifen", a, ya, 2.06, b, yb, 2.42)
            p.box("Glas", a + 0.012, *sorted((d * (half - 0.78), d * (half - 0.787)))[:1], 2.08, b - 0.012, sorted((d * (half - 0.78), d * (half - 0.787)))[1], 2.40)
        _fpatch(p, "Reifen", fy, d, -hw + 0.10, hw - 0.10, 0.25, 0.46, out=0.035, nx=16, nz=2)       # Rammschutz
        _fpatch(p, "Metall", fy, d, -0.28, 0.28, 0.31, 0.40, out=0.05, nx=4, nz=1)
        _fpatch(p, "Reifen", fy, d, -0.30, 0.30, 0.60, 0.66, out=0.004, nx=4, nz=1)
        w = fy(0.05, 1.14)
        _wiper(p, (0.05, w + d * 0.012, 1.12), (0.52, fy(0.52, 1.95) + d * 0.014, 1.95))
    _roof_box(p, -5.2, -2.3, 0.78, 3.06, 3.36, "Lack")
    _roof_box(p, 2.3, 5.2, 0.78, 3.06, 3.36, "Lack")
    _pantograph(p, 0.0, 3.10, 4.48)
    for yb in (-4.6, 4.6):                                       # Fahrwerke hinter der Schürze
        p.box("Reifen", -(hw - 0.12), yb - 1.15, 0.14, hw - 0.12, yb + 1.15, 0.30)
        for ya in (yb - 0.65, yb + 0.65):
            for s in (-1, 1):
                _rail_wheel(p, s, ya, 0.30, w=0.10)
    p.box("Reifen", -(hw - 0.14), -half + 0.9, 0.20, hw - 0.14, half - 0.9, 0.28)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.008)


def make_loco(name):
    """E-Lok: geknickte Fronten, Führerstände, Maschinenraum-Gitter, zwei Stromabnehmer, Puffer und Drehgestelle."""
    length, width, light_z = 12.0, 2.8, 1.10
    half, hw = length / 2, width / 2
    p = Piece(name)
    yb = half - 0.50
    rows = [(0.98, 0.03), (1.08, 0.0), (1.45, 0.0), (1.58, 0.0), (2.32, 0.0), (2.40, 0.004), (3.10, 0.05), (3.18, 0.06), (3.42, 0.09), (3.56, 0.16),
            (3.64, 0.28), (3.68, 0.44)]
    # Bänder: 1 Zierfeld unten | 2 heller Streifen | 3 Lack | 5 Scheiben | 7.. Dachrundung
    win = [(yb - 1.55, yb - 0.95), (yb - 0.72, yb - 0.38)]       # Türfenster, Seitenfenster je Führerstand
    ex = []
    for (a, b) in win:
        ex += [a, b, -a, -b]
    rake = lambda z: 0.10 * max(0.0, 1.9 - z) if z < 1.9 else 0.42 * ((z - 1.9) / 1.78) ** 1.15
    hull = _Hull(-yb, yb, hw, rows, front=(0.34, 0.24), rear=(0.34, 0.24), rake_f=rake, rake_r=rake, rake_len=0.9, extra=ex, crown=0.05, step=0.7)

    def side(y, j):
        if j == 5:
            return "Glas" if any(a < abs(y) < b for a, b in win) else "Lack"
        return {1: "Akzent", 2: "Wand"}.get(j, "Lack")
    hull.build(p, side, lambda f, j: {1: "Akzent", 2: "Wand", 5: "Glas"}.get(j, "Lack"))
    hull.snow_cap(p, -yb + 0.75, yb - 0.75, margin=0.12)
    for s in (-1, 1):
        def bx(role_name, y0, z0, y1, z1, out):
            zm = 0.5 * (z0 + z1)
            x = hw - hull._inset(zm)
            a, b = sorted((s * (x - 0.03), s * (x + out)))
            p.box(role_name, a, y0, z0, b, y1, z1)
        for yy in (-2.35, -0.80, 0.80, 2.35):                    # Lüftergitter mit Lamellen
            bx("Reifen", yy - 0.62, 2.42, yy + 0.62, 3.06, 0.030)
            for k in range(8):
                bx("Metall", yy - 0.58, 2.46 + k * 0.073, yy + 0.58, 2.49 + k * 0.073, 0.045)
            bx("Metall", yy - 0.66, 2.39, yy + 0.66, 2.42, 0.045)
            bx("Metall", yy - 0.66, 3.06, yy + 0.66, 3.09, 0.045)
        for d in (-1, 1):                                        # Führerstandstür, Griffstangen, Tritte
            y0, y1 = sorted((d * win[0][0] - d * 0.06, d * win[0][1] + d * 0.06))
            for y in (y0, y1):
                p.tube("Reifen", [(s * (hw + 0.001), y, 1.12), (s * (hw + 0.001), y, 2.32)], [0.008] * 2, sides=4, smooth=False, tip=False)
                p.tube("Metall", [(s * hw, y + (0.07 if y == y1 else -0.07), 1.20), (s * (hw + 0.05), y + (0.07 if y == y1 else -0.07), 1.25),
                                  (s * (hw + 0.05), y + (0.07 if y == y1 else -0.07), 2.15), (s * hw, y + (0.07 if y == y1 else -0.07), 2.20)],
                       [0.016] * 4, sides=6, tip=False)
            bx("Metall", y0 + 0.08, 1.72, y0 + 0.24, 1.76, 0.03)
            for z in (0.48, 0.78):
                a, b = sorted((s * (hw - 0.26), s * (hw - 0.02)))
                p.box("Metall", a, y0 + 0.05, z, b, y1 - 0.05, z + 0.03)
            for y in (y0 + 0.07, y1 - 0.07):
                p.box("Reifen", *(sorted((s * (hw - 0.05), s * (hw - 0.02)))[0], y - 0.02, 0.48), sorted((s * (hw - 0.05), s * (hw - 0.02)))[1], y + 0.02, 1.0)
        bx("Wand", -0.42, 1.80, 0.42, 1.98, 0.006)              # Nummernschild
        for k, w in enumerate((0.05, 0.05, 0.07, 0.03, 0.06, 0.05, 0.05)):
            bx("Reifen", -0.36 + k * 0.105, 1.845, -0.36 + k * 0.105 + w, 1.935, 0.010)
    for d, fy in ((-1, hull.front_y), (1, hull.rear_y)):
        lamp = "Leuchte" if d < 0 else "Ruecklicht"
        _fpatch(p, "Reifen", fy, d, -0.035, 0.035, 2.40, 3.12, out=0.006, nx=1)                      # Mittelsteg der Scheiben
        _fpatch(p, "Reifen", fy, d, -hw + 0.10, hw - 0.10, 2.32, 2.39, out=0.012, nx=14, nz=1)
        for s in (-1, 1):
            _fpatch(p, "Reifen", fy, d, s * 0.72, s * 1.20, 1.66, 1.92, out=0.008, nx=6)
            _fpatch(p, lamp, fy, d, s * 0.76, s * 0.93, 1.70, 1.88, out=0.022, nx=3, nz=1)
            _fpatch(p, "Ruecklicht", fy, d, s * 0.98, s * 1.15, 1.70, 1.88, out=0.022, nx=3, nz=1)
            _wiper(p, (s * 0.30, fy(s * 0.3, 2.44) + d * 0.02, 2.42), (s * 0.72, fy(s * 0.72, 2.95) + d * 0.018, 2.93))
            p.tube("Metall", [(s * 0.40, fy(s * 0.4, 2.2) + d * 0.0, 2.22), (s * 0.40, fy(s * 0.4, 2.2) + d * 0.05, 2.22), (s * 1.0, fy(s * 1.0, 2.2) + d * 0.05, 2.22),
                              (s * 1.0, fy(s * 1.0, 2.2), 2.22)], [0.014] * 4, sides=6, tip=False)
        _fpatch(p, "Reifen", fy, d, -0.18, 0.18, 3.26, 3.42, out=0.010, nx=4, nz=1)
        _fpatch(p, lamp, fy, d, -0.13, 0.13, 3.29, 3.39, out=0.024, nx=4, nz=1)
        ya, yc_ = sorted((d * (yb - 0.25), d * (yb + 0.06)))
        p.box("Reifen", -(hw - 0.12), ya, 0.72, hw - 0.12, yc_, 1.12)                                # Pufferbohle
        _buffers(p, d, d * (yb + 0.05), z=0.94, tip=0.42)
        q = [(-(hw - 0.35), d * (yb - 0.10), 0.30), (0.0, d * (yb + 0.10), 0.22), (hw - 0.35, d * (yb - 0.10), 0.30)]   # Schneeräumer
        for (a, b) in zip(q, q[1:]):
            o = Vector((0, 0, 0.42))
            p.polygon("Metall", [a, b, tuple(Vector(b) + o), tuple(Vector(a) + o)], up_hint=Vector((0, d, 0.1)))
            p.polygon("Reifen", [tuple(Vector(v) - Vector((0, d * 0.02, 0))) for v in (a, b, tuple(Vector(b) + o), tuple(Vector(a) + o))], up_hint=Vector((0, -d, 0)))
    for yp, d in ((-3.1, 1), (3.1, -1)):
        _pantograph(p, yp, 3.72, 4.55 if yp > 0 else 4.20, d)
    _roof_box(p, -1.35, 1.35, 0.70, 3.70, 3.95, "Metall")
    for y0, y1 in ((-2.45, -1.45), (1.45, 2.45)):                # Dachleitung auf Isolatoren
        for y in (y0, y1):
            p.cyl("Ruecklicht", 3.72, 3.90, 0.045, 0.035, segments=10, x=0.0, y=y)
        p.rod("Metall", (0, y0, 3.91), (0, y1, 3.91), 0.018, segments=6)
    p.box("Reifen", -(hw - 0.16), -yb + 0.3, 0.86, hw - 0.16, yb - 0.3, 1.02)
    p.box("Reifen", -(hw - 0.45), -1.35, 0.32, hw - 0.45, 1.35, 0.90)                                # Trafo unter dem Boden
    _bogie(p, hw, -3.4)
    _bogie(p, hw, 3.4)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.010)


def make_coach(name):
    """Personenwagen: Tonnendach, gerahmte Fenster mit Oberlicht, Einstiegstüren an den Enden, Faltenbalg."""
    length, width, light_z = 14.0, 2.8, 1.10
    half, hw = length / 2, width / 2
    p = Piece(name)
    ye = half - 0.35
    rows = [(0.98, 0.05), (1.10, 0.0), (1.92, 0.0), (2.04, 0.0), (2.14, 0.0), (2.76, 0.0), (3.06, 0.0), (3.20, 0.005), (3.40, 0.05), (3.58, 0.17),
            (3.72, 0.38), (3.80, 0.64)]
    # Bänder: 2 Zierstreifen | 4 Scheibe | 5 Oberlicht | 7.. Dachrundung
    win = [(-half + 2.4 + k * 1.31 - 0.50, -half + 2.4 + k * 1.31 + 0.50) for k in range(8)]
    ex = [v for w in win for v in w]
    hull = _Hull(-ye, ye, hw, rows, front=(0.10, 0.10), rear=(0.10, 0.10), extra=ex, crown=0.06, step=0.8)

    def side(y, j):
        if j in (4, 5):
            return "Glas" if any(a < y < b for a, b in win) else "Lack"
        return "Akzent" if j == 2 else ("Schornstein" if j >= 8 else "Lack")
    hull.build(p, side, lambda f, j: "Akzent" if j == 2 else ("Schornstein" if j >= 8 else "Lack"))
    hull.snow_cap(p, -ye + 0.15, ye - 0.15, margin=0.05)
    for s in (-1, 1):
        for (a, b) in win:                                       # Rahmen, Oberlicht-Steg
            x = s * (hw + 0.002)
            q = [(x, a, 2.14), (x, a, 3.06), (x, b, 3.06), (x, b, 2.14), (x, a, 2.14)]
            p.tube("Metall", q, [0.020] * 5, sides=4, smooth=False, tip=False)
            p.box("Metall", *(sorted((s * (hw - 0.01), s * (hw + 0.012)))[0], a, 2.745), sorted((s * (hw - 0.01), s * (hw + 0.012)))[1], b, 2.775)
        _hseam(p, lambda y, z: hw, 1.16, -ye + 0.12, ye - 0.12, rad=0.012, role_name="Metall", n=2)
        _hseam(p, lambda y, z: hw - 0.004, 3.21, -ye + 0.05, ye - 0.05, rad=0.022, role_name="Reifen", n=2)   # Regenrinne
        for yd in (-6.0, 6.0):                                   # Drehfalttür mit Fenstern, Griffen, Tritten
            x0, x1 = sorted((s * (hw - 0.03), s * (hw + 0.004)))
            p.box("Reifen", x0, yd - 0.48, 1.12, x1, yd + 0.48, 3.20)
            for e in (-1, 1):
                ya, yb = sorted((yd + e * 0.008, yd + e * 0.44))
                x0, x1 = sorted((s * (hw - 0.03), s * (hw + 0.007)))
                p.box("Lack", x0, ya, 1.16, x1, yb, 3.16)
                x0, x1 = sorted((s * (hw - 0.03), s * (hw + 0.009)))
                p.box("Glas", x0, ya + 0.07, 2.14, x1, yb - 0.07, 3.04)
            for e in (-0.54, 0.54):
                p.tube("Metall", [(s * hw, yd + e, 1.45), (s * (hw + 0.05), yd + e, 1.50), (s * (hw + 0.05), yd + e, 2.35), (s * hw, yd + e, 2.40)],
                       [0.015] * 4, sides=6, tip=False)
            for z in (0.46, 0.76):
                a, b = sorted((s * (hw - 0.30), s * (hw - 0.03)))
                p.box("Metall", a, yd - 0.40, z, b, yd + 0.40, z + 0.03)
            for e in (-0.38, 0.38):
                a, b = sorted((s * (hw - 0.06), s * (hw - 0.03)))
                p.box("Reifen", a, yd + e - 0.02, 0.46, b, yd + e + 0.02, 1.0)
    for d in (-1, 1):
        yt = d * ye
        for k in range(4):                                       # Faltenbalg in Falten
            y0, y1 = sorted((yt + d * k * 0.075, yt + d * (k * 0.075 + 0.045)))
            g = 0.03 if k % 2 else 0.0
            p.box("Reifen", -0.72 + g, y0, 1.16, 0.72 - g, y1, 3.24 - g)
        y0, y1 = sorted((yt, yt + d * 0.30))
        p.box("Reifen", -0.66, y0, 1.20, 0.66, y1, 3.18)
        p.box("Reifen", -(hw - 0.12), *sorted((yt - d * 0.2, yt + d * 0.02))[:1], 0.74, hw - 0.12, sorted((yt - d * 0.2, yt + d * 0.02))[1], 1.05)
        _buffers(p, d, yt, z=0.94, tip=0.33)
        for s in (-1, 1):
            ya, yb = sorted((yt - d * 0.01, yt + d * 0.03))
            a, b = sorted((s * 1.02, s * 1.20))
            p.box("Reifen", a - 0.02, ya, 1.38, b + 0.02, yb - 0.005 if d > 0 else yb, 1.60)
            p.box("Ruecklicht", a, *sorted((yt, yt + d * 0.045))[:1], 1.40, b, sorted((yt, yt + d * 0.045))[1], 1.58)
    for y in (-4.4, -1.5, 1.5, 4.4):                             # Dachlüfter
        p.cyl("Metall", 3.80, 3.93, 0.17, 0.17, segments=16, x=0.0, y=y)
        p.cyl("Metall", 3.93, 3.97, 0.23, 0.20, segments=16, x=0.0, y=y)
    p.box("Reifen", -(hw - 0.12), -ye + 0.1, 0.86, hw - 0.12, ye - 0.1, 1.02)
    for (y0, y1, w) in ((-2.6, -1.1, 0.75), (-0.7, 0.7, 0.95), (1.2, 2.5, 0.70)):                      # Kästen unter dem Boden
        p.box("Reifen", -w, y0, 0.40, w, y1, 0.90)
        for s in (-1, 1):
            a, b = sorted((s * w, s * (w + 0.012)))
            p.box("Metall", a, y0 + 0.10, 0.48, b, y1 - 0.10, 0.52)
    _bogie(p, hw, -4.6)
    _bogie(p, hw, 4.6)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return _finish(p, 0.008)


make_tram("tram_car")
make_loco("train_loco")
make_coach("train_coach")
for _info in _VEHICLE_INFO[-3:]:
    print("TT_VEHICLE %s L=%.2f B=%.2f Licht=%.2f" % _info)


# --- Schiebetüren (Bus, Straßenbahn, Personenwagen) ----------------------------------
# Je Modell und Seite (p = +X, n = -X; rechts in Fahrtrichtung = -X) drei Teile in Fahrzeug-Koordinaten:
#   <modell>_sdoorgap_<s>  dunkle Türöffnung knapp außen auf der Flanke
#   <modell>_sdoor_<s>a    vordere Flügel aller Türen dieser Seite (kleineres Y), geschlossene Lage
#   <modell>_sdoor_<s>b    hintere Flügel
# Das Spiel zeichnet sie nur an der Haltestelle: Flügel treten etwas heraus und schieben auseinander
# (Schiebeweg je Modell in main.cpp, kTransitDoorSlide).

def make_slide_doors(name, doors, x_out, z0, z1):
    for s, tag in ((1, "p"), (-1, "n")):
        mine = [(y0, y1) for (ds, y0, y1) in doors if ds == s]
        if not mine:
            continue
        g = Piece("%s_sdoorgap_%s" % (name, tag))
        for (y0, y1) in mine:
            xa, xb = s * x_out, s * (x_out + 0.006)
            g.box("Reifen", min(xa, xb), y0, z0, max(xa, xb), y1, z1)
        g.build()
        for half in ("a", "b"):
            q = Piece("%s_sdoor_%s%s" % (name, tag, half))
            for (y0, y1) in mine:
                ym = (y0 + y1) / 2
                ya, yb = (y0, ym - 0.01) if half == "a" else (ym + 0.01, y1)
                fa, fb = s * (x_out + 0.008), s * (x_out + 0.03)
                q.box("Reifen", min(fa, fb), ya, z0, max(fa, fb), yb, z1)
                ga, gb = s * (x_out + 0.012), s * (x_out + 0.034)
                q.box("Glas", min(ga, gb), ya + 0.06, z0 + 0.08, max(ga, gb), yb - 0.06, z1 - 0.08)
                ma, mb = s * (x_out + 0.03), s * (x_out + 0.036)
                q.box("Metall", min(ma, mb), ya + 0.02, z0 + 0.95, max(ma, mb), ya + 0.05, z1 - 0.6)
            q.build()


make_slide_doors("bus_city", [(-1, -4.55, -3.65), (-1, -0.05, 1.20)], 1.271, 0.44, 2.52)
make_slide_doors("tram_car", [(s, yc - 0.68, yc + 0.68) for s in (-1, 1) for yc in (-3.6, 0.0, 3.6)], 1.222, 0.32, 2.58)
make_slide_doors("train_coach", [(s, yd - 0.45, yd + 0.45) for s in (-1, 1) for yd in (-6.0, 6.0)], 1.41, 1.15, 3.2)
print("TT_SDOORS ok")
