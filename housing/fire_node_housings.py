"""
Forest fire node - parametric housings (CadQuery)
Units: mm.  World axes: X = along the belt (tangent to trunk), Y = away from the
tree (Y=0 is the tree side), Z = up.  Shells are open at the bottom (Z=0); the
bottom plate screws up into heat-set inserts from below.

Print orientation: shells lie on their sloped ROOF (no supports), plates flat.
Run:  python3 fire_node_housings.py   -> writes STEP + STL into ./out
"""
import math
import cadquery as cq

# ---------------- global print / hardware parameters ----------------
WALL = 2.4            # shell wall (6 perimeters @0.4)
ROOF = 3.0            # roof slab thickness
PLATE_T = 4.0         # bottom plate thickness
LIP_H = 3.0           # locating lip height on plate
LIP_W = 2.0
LIP_GAP = 0.4         # clearance lip <-> shell inner wall (per side)
INSERT_D = 4.2        # hole for M3 heat-set insert (M3 x 5.7 typical)
INSERT_DEPTH = 8.0
SCREW_D = 3.4         # M3 clearance
CBORE_D = 6.6         # counterbore for M3 pan/socket head (underside)
CBORE_DEPTH = 2.2     # -> use M3 x 8 screws
BELT_W = 25.0         # folded duct tape width
SLOT_H = BELT_W + 3.0
SLOT_D = 5.0          # belt slot depth (gap between back wall and rib bar)
RIB_BAR = 4.0         # rib bar thickness in front of slot (tree side)
LED_HOLE_D = 6.2      # KY-026 5 mm IR LED, loose
SENSOR_TILT = 25.0    # deg, look downward
SENSOR_CONE = 15.0    # deg, half-angle of hood flare
ZIP_SLOT = (5.0, 2.6) # zip-tie slot size (x, y)
GRID = 12.0           # zip-tie slot grid pitch

# rocker switch (measure yours!)
SW_CUT = (30.2, 10.2)     # panel cut-out
SW_POCKET_MARGIN = 4.0    # thinned area around cut-out for snap clips
SW_PANEL_T = 2.0          # plate thickness at the switch

# MQ-2 / MQ-x module
MQ_HOLE_D = 22.0          # sensor can ~19.5-20 mm


def roof_slope(Hb, Hf, D):
    return (Hb - Hf) / D


def shell(W, D, Hb, Hf, col, ov_side, ov_front, pil_w, pil_d, sensor_z,
          ribs_x, rib_w, slot_zs, roof_hole=None):
    s = roof_slope(Hb, Hf, D)
    a = math.atan(s)
    # --- outer walls body (side profile in YZ, extruded along X)
    prof = [(0, 0), (D, 0), (D, Hf), (0, Hb)]
    body = (cq.Workplane("YZ").polyline(prof).close().extrude(W))
    # --- cavity
    tr = ROOF / math.cos(a)
    cav_prof = [(WALL, -1), (D - WALL, -1),
                (D - WALL, Hb - s * (D - WALL) - tr),
                (WALL, Hb - s * WALL - tr)]
    cavity = (cq.Workplane("YZ").polyline(cav_prof).close()
              .extrude(W - 2 * WALL).translate((WALL, 0, 0)))
    # --- corner columns with insert holes (full height -> no overhang)
    cols = None
    for cx in (WALL, W - WALL - col):
        for cy in (WALL, D - WALL - col):
            c = cq.Workplane("XY").box(col, col, Hb, centered=False).translate((cx, cy, 0))
            cols = c if cols is None else cols.union(c)
    cols = cols.intersect(body)
    sh = body.cut(cavity).union(cols)
    # --- roof slab with drip overhang (sides + front), coplanar top
    y1 = D + ov_front
    roof_prof = [(0, Hb), (y1, Hb - s * y1), (y1, Hb - s * y1 - tr), (0, Hb - tr)]
    slab = (cq.Workplane("YZ").polyline(roof_prof).close()
            .extrude(W + 2 * ov_side).translate((-ov_side, 0, 0)))
    sh = sh.union(slab)
    # --- sensor pilaster on front wall (full height)
    px0 = W / 2 - pil_w / 2
    zr = lambda y: Hb - s * y - tr / 2   # stays inside the roof slab
    pp = [(D - 0.5, 0), (D + pil_d, 0), (D + pil_d, zr(D + pil_d)), (D - 0.5, zr(D - 0.5))]
    pil = (cq.Workplane("YZ").polyline(pp).close().extrude(pil_w)
           .translate((px0, 0, 0)))
    sh = sh.union(pil)
    # --- back ribs with belt slots; rib top follows roof plane
    rd = SLOT_D + RIB_BAR
    for rx in ribs_x:
        rp = [(-rd, 0), (0.5, 0), (0.5, Hb - s * 0.5), (-rd, Hb + s * rd)]
        rib = (cq.Workplane("YZ").polyline(rp).close().extrude(rib_w)
               .translate((rx - rib_w / 2, 0, 0)))
        sh = sh.union(rib)
        for zc in slot_zs:
            slot = (cq.Workplane("XY").box(rib_w + 2, SLOT_D, SLOT_H)
                    .translate((rx, -SLOT_D / 2, zc)))
            sh = sh.cut(slot)
    # --- insert holes (from below)
    for cx in (WALL + col / 2, W - WALL - col / 2):
        for cy in (WALL + col / 2, D - WALL - col / 2):
            h = (cq.Workplane("XY").circle(INSERT_D / 2).extrude(INSERT_DEPTH)
                 .translate((cx, cy, -0.01)))
            sh = sh.cut(h)
    # --- flame sensor hole: straight LED bore + flared hood, tilted down
    t = math.radians(SENSOR_TILT)
    d = cq.Vector(0, math.cos(t), -math.sin(t))
    start = cq.Vector(W / 2, D - WALL - 2.0, sensor_z)
    L = (WALL + pil_d + 6) / math.cos(t)
    bore = cq.Solid.makeCylinder(LED_HOLE_D / 2, L + 4, start - d * 2, d)
    r2 = LED_HOLE_D / 2 + (L - WALL - 2) * math.tan(math.radians(SENSOR_CONE))
    cone_start = start + d * (WALL + 2.0)
    cone = cq.Solid.makeCone(LED_HOLE_D / 2, r2, L, cone_start, d)
    sh = sh.cut(cq.Workplane().add(bore)).cut(cq.Workplane().add(cone))
    # --- optional roof hole for solar panel leads (under the panel)
    if roof_hole:
        hx, hy, hd = roof_hole
        zt = Hb - s * hy
        hole = (cq.Workplane("XY").circle(hd / 2).extrude(40)
                .translate((hx, hy, zt - 20)))
        sh = sh.cut(hole)
    return sh


def plate(W, D, col, round_holes=(), switch=None, mq=None, extra_keepout=()):
    """Bottom plate: flush outline, locating lip, counterbored M3 holes,
    cable holes, optional switch + MQ sensor, zip-tie slot grid."""
    p = cq.Workplane("XY").box(W, D, PLATE_T, centered=False).translate((0, 0, -PLATE_T))
    # locating lip (inside shell), corners cut for columns
    lo = WALL + LIP_GAP
    outer = cq.Workplane("XY").box(W - 2 * lo, D - 2 * lo, LIP_H, centered=False).translate((lo, lo, 0))
    inner = cq.Workplane("XY").box(W - 2 * (lo + LIP_W), D - 2 * (lo + LIP_W), LIP_H + 2,
                                   centered=False).translate((lo + LIP_W, lo + LIP_W, -1))
    lip = outer.cut(inner)
    cc = col + 0.8
    for cx in (WALL - 0.5, W - WALL - cc + 0.5):
        for cy in (WALL - 0.5, D - WALL - cc + 0.5):
            lip = lip.cut(cq.Workplane("XY").box(cc, cc, LIP_H + 2, centered=False)
                          .translate((cx, cy, -1)))
    p = p.union(lip)
    keep = []  # (x, y, r) keep-out circles for the zip grid
    # screw holes + counterbores from below
    for cx in (WALL + col / 2, W - WALL - col / 2):
        for cy in (WALL + col / 2, D - WALL - col / 2):
            p = p.cut(cq.Workplane("XY").circle(SCREW_D / 2).extrude(PLATE_T + 2)
                      .translate((cx, cy, -PLATE_T - 1)))
            p = p.cut(cq.Workplane("XY").circle(CBORE_D / 2).extrude(CBORE_DEPTH + 1)
                      .translate((cx, cy, -PLATE_T - 1)))
            keep.append((cx, cy, col))
    for (hx, hy, hd) in round_holes:
        p = p.cut(cq.Workplane("XY").circle(hd / 2).extrude(PLATE_T + 2)
                  .translate((hx, hy, -PLATE_T - 1)))
        keep.append((hx, hy, hd / 2 + 4))
    rects = []
    if switch:
        sx, sy, rot = switch
        cw, ch = SW_CUT if not rot else SW_CUT[::-1]
        pw, ph = cw + 2 * SW_POCKET_MARGIN, ch + 2 * SW_POCKET_MARGIN
        p = p.cut(cq.Workplane("XY").box(cw, ch, PLATE_T + 2).translate((sx, sy, -PLATE_T / 2)))
        pocket_depth = PLATE_T - SW_PANEL_T
        p = p.cut(cq.Workplane("XY").box(pw, ph, pocket_depth + 1)
                  .translate((sx, sy, -pocket_depth / 2 + 0.5)))
        rects.append((sx - pw / 2 - 3, sy - ph / 2 - 3, sx + pw / 2 + 3, sy + ph / 2 + 3))
    if mq:
        mx, my = mq
        p = p.cut(cq.Workplane("XY").circle(MQ_HOLE_D / 2).extrude(PLATE_T + 2)
                  .translate((mx, my, -PLATE_T - 1)))
        keep.append((mx, my, MQ_HOLE_D / 2 + 5))
    for r in extra_keepout:
        rects.append(r)
    # zip-tie slot grid
    margin = WALL + LIP_GAP + LIP_W + 3.5
    nx = int((W - 2 * margin) // GRID)
    ny = int((D - 2 * margin) // GRID)
    x0 = (W - nx * GRID) / 2
    y0 = (D - ny * GRID) / 2
    n = 0
    for i in range(nx + 1):
        for j in range(ny + 1):
            x, y = x0 + i * GRID, y0 + j * GRID
            if x < margin or x > W - margin or y < margin or y > D - margin:
                continue
            if any(math.hypot(x - kx, y - ky) < kr + 3 for kx, ky, kr in keep):
                continue
            if any(a <= x <= c and b <= y <= d for a, b, c, d in rects):
                continue
            p = p.cut(cq.Workplane("XY").box(ZIP_SLOT[0], ZIP_SLOT[1], PLATE_T + 2)
                      .translate((x, y, -PLATE_T / 2)))
            n += 1
    return p, n


# ====================== MAIN HOUSING ======================
M = dict(W=150.0, D=110.0, Hb=95.0, Hf=63.0, col=9.0)
main_shell = shell(M["W"], M["D"], M["Hb"], M["Hf"], M["col"],
                   ov_side=4.0, ov_front=11.0, pil_w=26.0, pil_d=9.0, sensor_z=40.0,
                   ribs_x=(25.0, 125.0), rib_w=14.0, slot_zs=(24.0, 69.0),
                   roof_hole=(75.0, 40.0, 7.0))
main_plate, main_slots = plate(
    M["W"], M["D"], M["col"],
    round_holes=[(x, 15.0, 7.0) for x in (35, 55, 75, 95, 115)],   # cable / DS18B20 glands
    switch=(136.0 - 3.0, 50.0, True),                              # rocker, long side along Y
    mq=(113.0, 93.0))

# ====================== SMALL HOUSING (x3) ======================
S = dict(W=70.0, D=44.0, Hb=50.0, Hf=40.0, col=8.0)
small_shell = shell(S["W"], S["D"], S["Hb"], S["Hf"], S["col"],
                    ov_side=3.0, ov_front=10.0, pil_w=20.0, pil_d=7.0, sensor_z=22.0,
                    ribs_x=(11.0, 59.0), rib_w=10.0, slot_zs=(25.0,))
small_plate, small_slots = plate(S["W"], S["D"], S["col"],
                                 round_holes=[(35.0, 13.0, 7.0)])


def print_pose(part, Hb, Hf, D):
    """Rotate a shell so its roof lies flat on the bed (Z=0)."""
    a = math.degrees(math.atan(roof_slope(Hb, Hf, D)))
    # roof normal is (0, sin a, cos a); flip so it points -Z
    r = part.rotate((0, 0, 0), (1, 0, 0), 180 + a)
    bb = r.val().BoundingBox()
    return r.translate((-bb.xmin, -bb.ymin, -bb.zmin))


if __name__ == "__main__":
    import os
    os.makedirs("out", exist_ok=True)
    parts = {
        "main_shell": main_shell, "main_plate": main_plate,
        "small_shell": small_shell, "small_plate": small_plate,
    }
    for name, prt in parts.items():
        cq.exporters.export(prt, f"out/{name}.step")
    # print-ready STLs
    cq.exporters.export(print_pose(main_shell, M["Hb"], M["Hf"], M["D"]), "out/main_shell_PRINT.stl", tolerance=0.02, angularTolerance=0.1)
    cq.exporters.export(print_pose(small_shell, S["Hb"], S["Hf"], S["D"]), "out/small_shell_PRINT.stl", tolerance=0.02, angularTolerance=0.1)
    cq.exporters.export(main_plate.rotate((0,0,0),(1,0,0),0).translate((0,0,PLATE_T)), "out/main_plate_PRINT.stl", tolerance=0.02, angularTolerance=0.1)
    cq.exporters.export(small_plate.translate((0,0,PLATE_T)), "out/small_plate_PRINT.stl", tolerance=0.02, angularTolerance=0.1)
    # combined assembly STEP (design pose)
    asm = cq.Assembly()
    asm.add(main_shell, name="main_shell", color=cq.Color(0.85, 0.85, 0.82))
    asm.add(main_plate, name="main_plate", color=cq.Color(0.35, 0.55, 0.45))
    off = M["W"] + 40
    for k in range(3):
        asm.add(small_shell, name=f"small_shell_{k+1}", loc=cq.Location((off + k * 100, 0, 0)), color=cq.Color(0.85, 0.85, 0.82))
        asm.add(small_plate, name=f"small_plate_{k+1}", loc=cq.Location((off + k * 100, 0, 0)), color=cq.Color(0.35, 0.55, 0.45))
    asm.save("out/fire_node_all_parts.step")
    print("zip slots main/small:", main_slots, small_slots)
