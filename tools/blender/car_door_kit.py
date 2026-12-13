# TinyTown – aufklappbare Fahrertür / Beifahrertür für die Pkw aus vehicle_kit.py
#
# Wird von make_kit.py nach vehicle_kit.py mit exec() geladen (nutzt Piece, _CAR_DOORS ...).
# Je Modell und Seite zwei Teile, beide in Fahrzeug-Koordinaten (geschlossene Lage):
#   <modell>_door_p / _door_n       vordere Tür auf der +x- bzw. -x-Seite (Blech unten, Scheibe oben)
#   <modell>_doorgap_p / _doorgap_n dunkle Türöffnung, liegt knapp außen auf der Flanke
# Das Spiel zeichnet beide nur, solange die Tür offen ist, und dreht die Tür um ihre Vorderkante
# (Scharnier = vorderste, äußerste Ecke der Begrenzung).

def _door_sheet(p, role_name, pos_fn, x_fn, s, nu, nv, thick):
    """Dünne Platte: pos_fn(u, v) -> (y, z), Außenfläche bei |x| = x_fn(y, z), innen thick tiefer."""
    outer = []
    inner = []
    for j in range(nv + 1):
        ro = []
        ri = []
        for i in range(nu + 1):
            y, z = pos_fn(i / nu, j / nv)
            x = x_fn(y, z)
            ro.append(p.bm.verts.new((s * x, y, z)))
            ri.append(p.bm.verts.new((s * (x - thick), y, z)))
        outer.append(ro)
        inner.append(ri)
    faces = []
    for j in range(nv):
        for i in range(nu):
            faces.append(p.bm.faces.new((outer[j][i], outer[j][i + 1], outer[j + 1][i + 1], outer[j + 1][i])))
            faces.append(p.bm.faces.new((inner[j][i], inner[j + 1][i], inner[j + 1][i + 1], inner[j][i + 1])))
    # Ränder schließen
    rim = [(outer[0][i], outer[0][i + 1], inner[0][i + 1], inner[0][i]) for i in range(nu)]
    rim += [(outer[nv][i], outer[nv][i + 1], inner[nv][i + 1], inner[nv][i]) for i in range(nu)]
    rim += [(outer[j][0], outer[j + 1][0], inner[j + 1][0], inner[j][0]) for j in range(nv)]
    rim += [(outer[j][nu], outer[j + 1][nu], inner[j + 1][nu], inner[j][nu]) for j in range(nv)]
    for q in rim:
        faces.append(p.bm.faces.new(q))
    p._assign(faces, role_name, recalc=True)


def make_car_doors(d):
    hw_fn, gwf = d["hw_fn"], d["gwf"]
    y0, y1 = d["y0"] + 0.012, d["y1"] - 0.012
    zb, belt, roof = d["zb"], d["belt"], d["roof"]
    y_a, y_a2, y_c, y_c2 = d["y_a"], d["y_a2"], d["y_c"], d["y_c2"]
    z0 = zb + 0.11
    zl = belt - 0.03     # Oberkante Blech
    zt = roof - 0.025    # Oberkante Scheibe

    def t_of(z):
        return max(0.0, min(1.0, (z - belt) / max(0.05, roof - belt)))

    def win_front(z):
        return max(y0 + 0.03, y_a + (y_a2 - y_a) * t_of(z) + 0.05)

    def win_rear(z):
        return min(y1 - 0.03, y_c + (y_c2 - y_c) * t_of(z) - 0.05)

    for s, tag in ((1, "p"), (-1, "n")):
        # --- Tür ---------------------------------------------------------------------
        p = Piece("%s_door_%s" % (d["name"], tag))
        _door_sheet(p, "Lack", lambda u, v: (y0 + (y1 - y0) * u, z0 + (zl - z0) * v),
                    lambda y, z: hw_fn(y, z) + 0.008, s, 8, 6, 0.05)
        # Scheibe mit Rahmen
        _door_sheet(p, "Glas", lambda u, v: (win_front(belt + (zt - belt) * v) + (win_rear(belt + (zt - belt) * v)
                                                                                  - win_front(belt + (zt - belt) * v)) * u,
                                              belt + (zt - belt) * v),
                    lambda y, z: gwf(z) + 0.012, s, 3, 4, 0.012)
        frame = [(win_front(belt), belt), (win_front(zt), zt), (win_rear(zt), zt), (win_rear(belt), belt)]
        for (ya, za), (yb, zb_) in zip(frame, frame[1:]):
            p.rod("Lack", (s * (gwf(za) + 0.016), ya, za), (s * (gwf(zb_) + 0.016), yb, zb_), 0.018,
                  segments=4, smooth=False)
        p.rod("Lack", (s * (gwf(belt) + 0.016), win_front(belt), belt - 0.01),
              (s * (gwf(belt) + 0.016), win_rear(belt), belt - 0.01), 0.022, segments=4, smooth=False)
        # Griff, Innenverkleidung (dunkel, sieht man bei offener Tür)
        hy = y0 + min(0.50, (y1 - y0) * 0.7)
        hz = belt - 0.11
        hx = hw_fn(hy, hz) + 0.008
        p.box("Metall", s * (hx - 0.004), hy, hz - 0.018, s * (hx + 0.018), hy + 0.13, hz + 0.018)
        _door_sheet(p, "Reifen", lambda u, v: (y0 + 0.05 + (y1 - y0 - 0.10) * u, z0 + 0.06 + (zl - z0 - 0.08) * v),
                    lambda y, z: hw_fn(y, z) + 0.008 - 0.05, s, 4, 3, 0.012)
        p.build(bevel=0.006)

        # --- dunkle Öffnung auf der Flanke --------------------------------------------
        g = Piece("%s_doorgap_%s" % (d["name"], tag))
        _door_sheet(g, "Reifen", lambda u, v: (y0 + (y1 - y0) * u, z0 + (zl - z0) * v),
                    lambda y, z: hw_fn(y, z) + 0.028, s, 8, 6, 0.006)
        _door_sheet(g, "Reifen", lambda u, v: (win_front(belt - 0.03 + (zt - belt + 0.03) * v)
                                               + (win_rear(belt - 0.03 + (zt - belt + 0.03) * v)
                                                  - win_front(belt - 0.03 + (zt - belt + 0.03) * v)) * u,
                                               belt - 0.03 + (zt - belt + 0.03) * v),
                    lambda y, z: gwf(z) + 0.03, s, 3, 4, 0.006)
        # Sitz-Lehne (hellerer Stoff), sieht man durch die Öffnung
        sy = y0 + (y1 - y0) * 0.62
        sx = hw_fn(sy, belt) + 0.034
        g.box("Reifen", s * sx, sy - 0.02, belt - 0.12, s * (sx + 0.006), sy + 0.16, belt + 0.18)
        g.build()


for _d in _CAR_DOORS:
    make_car_doors(_d)
print("TT_DOORS %d" % len(_CAR_DOORS))
