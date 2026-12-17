# TinyTown – Nahverkehr: Straßenbahn (und später Zug, Haltestellen).
#
# Wird von make_kit.py mit exec() geladen (nach vehicle_kit.py) und nutzt dessen Baukasten.
# Gleiche Regeln wie die Fahrzeuge: X quer, Z oben, VORNE = -Y, Ursprung = Mitte unten.
# Rollen wie bei den Fahrzeugen (Lack = Linienfarbe über die Palette, Dach mit Schnee, Glas, Reifen ...).
# Länge/Breite stehen auch in src/game/VehicleCatalog.cpp ("tram_car").


def _tram_end(p, hw, y_tip, d, light_z):
    """Führerstand an einem Ende (d = -1 vorne, +1 hinten): schräge Front, große Scheibe, Lampen."""
    for k in range(5):  # Front leicht gerundet: Stufen nach außen kürzer
        t = k / 4.0
        w = hw - 0.05 - t * t * 0.35
        p.box("Lack", -w, y_tip - d * (0.06 + k * 0.08), 0.30, w, y_tip - d * (0.14 + k * 0.08), 1.05)
    p.box("Glas", -(hw - 0.22), y_tip - d * 0.05, 1.10, hw - 0.22, y_tip - d * 0.38, 2.62)
    p.box("Reifen", -(hw - 0.25), y_tip - d * 0.02, 2.66, hw - 0.25, y_tip - d * 0.30, 2.98)
    p.box("Schild", -0.85, y_tip - d * 0.005, 2.70, 0.85, y_tip - d * 0.05, 2.92)    # Liniennummer/Ziel
    for s in (-1, 1):
        _rect_lamp(p, "Leuchte" if d < 0 else "Ruecklicht", s * (hw - 0.55), s * (hw - 0.22), y_tip,
                   light_z - 0.08, light_z + 0.08, front=d < 0)
    p.box("Reifen", -(hw - 0.15), y_tip - d * 0.02, 0.22, hw - 0.15, y_tip - d * 0.25, 0.40)  # Kupplungsblende


def make_tram(name):
    """Niederflur-Straßenbahn, Zweirichtungswagen: lange Fensterbänder, Doppeltüren rechts und links,
    Stromabnehmer auf dem Dach, verkleidete Drehgestelle."""
    length, width, light_z = 14.0, 2.40, 0.80
    half, hw = length / 2, width / 2
    p = Piece(name)
    y0, y1 = -half + 0.42, half - 0.42
    # Wagenkasten
    p.box("Lack", -hw, y0, 0.30, hw, y1, 1.05)                                 # Brüstung
    p.box("Akzent", -hw - 0.005, y0, 0.30, hw + 0.005, y1, 0.42)              # Schürze unten
    p.box("Lack", -hw, y0, 2.62, hw, y1, 2.98)                                # Fries über den Fenstern
    p.box("Dach", -(hw - 0.12), y0 + 0.1, 2.98, hw - 0.12, y1 - 0.1, 3.08)
    # Fensterband mit Holmen
    for s in (-1, 1):
        x = s * hw
        p.box("Glas", x - s * 0.04, y0, 1.05, x + s * 0.002, y1, 2.62)
        y = y0
        while y <= y1 + 0.01:
            p.box("Lack", x - s * 0.02, y - 0.07, 1.05, x + s * 0.012, y + 0.07, 2.62)
            y += 1.45
        p.box("Akzent", x, y0, 0.95, x + s * 0.012, y1, 1.05)                  # Zierlinie
    # Doppeltüren (beide Seiten, Zweirichtungswagen)
    for s in (-1, 1):
        x = s * (hw + 0.012)
        for yc in (-3.6, 0.0, 3.6):
            p.box("Reifen", x - s * 0.02, yc - 0.68, 0.32, x + s * 0.006, yc + 0.68, 2.58)
            p.box("Glas", x - s * 0.015, yc - 0.62, 0.40, x + s * 0.01, yc + 0.62, 2.50)
            p.box("Metall", x - s * 0.015, yc - 0.02, 0.40, x + s * 0.012, yc + 0.02, 2.50)
    _tram_end(p, hw, -half, -1, light_z)
    _tram_end(p, hw, half, 1, light_z)
    # Dachaufbauten: Klima, Stromabnehmer (Scherenform) mit Wippe
    p.box("Metall", -0.80, -4.4, 3.08, 0.80, -2.2, 3.34)
    p.box("Metall", -0.80, 2.2, 3.08, 0.80, 4.4, 3.34)
    p.box("Reifen", -0.55, -0.9, 3.08, 0.55, 0.9, 3.20)
    for s in (-1, 1):
        p.rod("Metall", (s * 0.35, -0.7, 3.20), (s * 0.30, 0.0, 3.85), 0.025, segments=5, smooth=False)
        p.rod("Metall", (s * 0.30, 0.0, 3.85), (s * 0.35, 0.6, 4.45), 0.022, segments=5, smooth=False)
    p.box("Metall", -0.85, 0.52, 4.43, 0.85, 0.68, 4.50)                       # Wippe am Fahrdraht
    p.box("Reifen", -0.95, 0.55, 4.40, -0.82, 0.65, 4.47)
    p.box("Reifen", 0.82, 0.55, 4.40, 0.95, 0.65, 4.47)
    # Drehgestelle (meist verkleidet: nur Räder unten sichtbar)
    for yb in (-4.6, 4.6):
        p.box("Reifen", -(hw - 0.18), yb - 1.05, 0.08, hw - 0.18, yb + 1.05, 0.32)
        for ya in (yb - 0.65, yb + 0.65):
            for s in (-1, 1):
                p.rod("Metall", (s * 0.72, ya, 0.30), (s * 0.80, ya, 0.30), 0.30, segments=14, smooth=True)
    # Spiegel (Kameraarme) vorne und hinten
    for d in (-1, 1):
        for s in (-1, 1):
            p.rod("Reifen", (s * (hw - 0.02), d * (half - 0.35), 2.35), (s * (hw + 0.22), d * (half - 0.25), 2.30),
                  0.02, segments=4, smooth=False)
            p.box("Reifen", s * (hw + 0.18), d * (half - 0.32), 2.05, s * (hw + 0.27), d * (half - 0.18), 2.32)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.02)


make_tram("tram_car")


def _bogie(p, hw, yc):
    """Drehgestell: Rahmen, zwei Radsätze, Federn."""
    p.box("Reifen", -(hw - 0.35), yc - 1.2, 0.35, hw - 0.35, yc + 1.2, 0.75)
    for ya in (yc - 0.8, yc + 0.8):
        for s in (-1, 1):
            p.rod("Metall", (s * 0.70, ya, 0.45), (s * 0.80, ya, 0.45), 0.45, segments=16, smooth=True)
            p.rod("Reifen", (s * 0.82, ya, 0.45), (s * 0.86, ya, 0.45), 0.18, segments=8, smooth=False)


def make_loco(name):
    """E-Lok: kantiger Kasten, Führerstände an beiden Enden, Lüftergitter, Stromabnehmer, Puffer."""
    length, width, light_z = 12.0, 2.8, 1.10
    half, hw = length / 2, width / 2
    p = Piece(name)
    y0, y1 = -half + 0.35, half - 0.35
    p.box("Reifen", -(hw - 0.1), y0, 0.75, hw - 0.1, y1, 1.15)            # Rahmen
    p.box("Lack", -hw, y0 + 0.15, 1.15, hw, y1 - 0.15, 3.55)               # Kasten
    p.box("Akzent", -hw - 0.005, y0 + 0.15, 1.15, hw + 0.005, y1 - 0.15, 1.45)
    p.box("Dach", -(hw - 0.2), y0 + 0.3, 3.55, hw - 0.2, y1 - 0.3, 3.75)
    for s in (-1, 1):
        x = s * (hw + 0.01)
        for yy in (-2.6, -0.9, 0.9, 2.6):                                     # Lüftergitter
            p.box("Reifen", x - s * 0.02, yy - 0.6, 2.35, x, yy + 0.6, 3.15)
            for k in range(5):
                p.box("Metall", x - s * 0.025, yy - 0.55 + k * 0.27, 2.38, x + s * 0.004, yy - 0.5 + k * 0.27, 3.12)
        for yd in (-half + 1.3, half - 1.3):                                  # Führerstandstür + Fenster
            p.box("Reifen", x - s * 0.02, yd - 0.4, 1.5, x, yd + 0.4, 3.2)
            p.box("Glas", x - s * 0.015, yd - 0.32, 2.4, x + s * 0.004, yd + 0.32, 3.05)
    for d in (-1, 1):                                                         # Stirnseiten
        yt = d * (half - 0.5)
        p.box("Glas", -(hw - 0.25), yt - d * 0.02, 2.35, hw - 0.25, yt + d * 0.03, 3.25)
        p.box("Lack", -0.06, yt - d * 0.02, 2.35, 0.06, yt + d * 0.04, 3.25)
        p.box("Reifen", -(hw - 0.1), yt - d * 0.05, 0.75, hw - 0.1, yt + d * 0.25, 1.15)
        for s in (-1, 1):
            p.rod("Metall", (s * 0.85, yt, 1.0), (s * 0.85, yt + d * 0.45, 1.0), 0.17, segments=10, smooth=True)
            _rect_lamp(p, "Leuchte" if d < 0 else "Ruecklicht", s * 0.95, s * 1.2, yt + d * 0.03, 1.65, 1.85, front=d < 0)
        _rect_lamp(p, "Leuchte" if d < 0 else "Ruecklicht", -0.12, 0.12, yt + d * 0.03, 3.4, 3.5, front=d < 0)
    for yp in (-2.6, 2.6):                                                     # Stromabnehmer
        p.box("Metall", -0.5, yp - 0.4, 3.75, 0.5, yp + 0.4, 3.85)
        p.rod("Metall", (0.0, yp - 0.3, 3.85), (0.0, yp + 0.3, 4.5), 0.03, segments=5, smooth=False)
        p.box("Metall", -0.8, yp + 0.25, 4.48, 0.8, yp + 0.35, 4.55)
    _bogie(p, hw, -3.4)
    _bogie(p, hw, 3.4)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.02)


def make_coach(name):
    """Personenwagen: lange Fensterreihe, Einstiegstüren an den Enden, Übergänge mit Faltenbalg."""
    length, width, light_z = 14.0, 2.8, 1.10
    half, hw = length / 2, width / 2
    p = Piece(name)
    y0, y1 = -half + 0.35, half - 0.35
    p.box("Reifen", -(hw - 0.1), y0, 0.75, hw - 0.1, y1, 1.10)
    p.box("Lack", -hw, y0, 1.10, hw, y1, 3.50)
    p.box("Akzent", -hw - 0.005, y0, 1.95, hw + 0.005, y1, 2.05)
    p.box("Dach", -(hw - 0.1), y0 + 0.05, 3.50, hw - 0.1, y1 - 0.05, 3.62)
    p.box("Dach", -(hw - 0.5), y0 + 0.1, 3.62, hw - 0.5, y1 - 0.1, 3.78)
    for s in (-1, 1):
        x = s * (hw + 0.004)
        yy = -half + 2.4
        while yy < half - 2.3:
            p.box("Glas", x - s * 0.02, yy - 0.55, 2.15, x, yy + 0.55, 3.05)
            yy += 1.35
        for yd in (-half + 1.0, half - 1.0):
            p.box("Reifen", x - s * 0.02, yd - 0.45, 1.15, x + s * 0.003, yd + 0.45, 3.2)
            p.box("Glas", x - s * 0.018, yd - 0.18, 2.3, x + s * 0.006, yd + 0.18, 3.0)
    for d in (-1, 1):
        yt = d * (half - 0.35)
        p.box("Reifen", -0.8, yt, 1.2, 0.8, yt + d * 0.3, 3.2)                  # Faltenbalg
        for s in (-1, 1):
            p.rod("Metall", (s * 0.85, yt, 1.0), (s * 0.85, yt + d * 0.3, 1.0), 0.16, segments=10, smooth=True)
    _bogie(p, hw, -4.6)
    _bogie(p, hw, 4.6)
    _VEHICLE_INFO.append((name, length, width, light_z))
    return p.build(bevel=0.02)


make_loco("train_loco")
make_coach("train_coach")
print("TT_VEHICLE %s L=%.2f B=%.2f Licht=%.2f" % _VEHICLE_INFO[-1])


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
