#!/usr/bin/env python3
"""Builds src/resources/icons/lucide.txt from the Lucide icon set (ISC licence).

Each line is "name<TAB>path data" where the path data uses only absolute M, L, C and Z
(arcs, circles, rectangles and lines are converted), so the C++ side (IconSet) can draw
them with a tiny parser and no Qt SVG module. Icons are 24x24 line drawings meant to be
stroked with width 2, round caps and joins.

    npm pack lucide-static && tar xzf lucide-static-*.tgz
    pip install svgelements
    python3 tools/make_icons.py package/icon-nodes.json src/resources/icons/lucide.txt
"""
import json, sys
from svgelements import Path, Circle, Ellipse, Rect, Line, Polyline, Polygon, Move, Close, Line as L2, CubicBezier, QuadraticBezier, Arc

ICONS = """
activity alarm-clock anchor aperture archive arrow-down arrow-down-left arrow-down-right arrow-left arrow-right arrow-up
arrow-up-down arrow-up-left arrow-up-right asterisk at-sign award badge badge-check badge-dollar-sign badge-info
badge-percent baggage-claim ban banknote battery bell bell-off bell-ring binary bluetooth book book-open bookmark bot box
boxes braces brain briefcase brush bug building cake calculator calendar calendar-check calendar-days calendar-plus
calendar-range camera car card-sim cast chart-area chart-bar chart-bar-big chart-column chart-line chart-no-axes-column
chart-pie chart-scatter chart-spline check check-check chevron-down chevron-left chevron-right chevron-up chevrons-left
chevrons-right chevrons-up-down circle circle-check circle-dashed circle-dollar-sign circle-dot circle-minus circle-pause
circle-play circle-plus circle-stop circle-user circle-x clipboard clipboard-check clipboard-list clock cloud cloud-download
cloud-upload code code-xml cog coins columns-2 command compass component contact cookie copy cpu credit-card crop crown
cup-soda database delete diamond dice-5 disc dollar-sign download droplet dumbbell earth ellipsis ellipsis-vertical equal
euro expand external-link eye eye-off factory fan file file-check file-code file-down file-input file-output file-plus
file-search file-spreadsheet file-text file-up file-x files film flag flame flask-conical folder folder-open folder-plus
folders frame funnel gamepad-2 gauge gem gift git-branch globe graduation-cap grid-2x2 grid-3x3 grip-vertical hammer hand
hard-drive hash headphones heart heart-pulse hospital hourglass house image images import inbox info italic key keyboard lamp
landmark languages laptop layers layout-dashboard layout-grid layout-list layout-panel-left layout-panel-top layout-template
leaf library life-buoy lightbulb link list list-checks list-filter list-ordered list-plus list-todo loader loader-circle lock
lock-open log-in log-out mail mails map map-pin maximize maximize-2 medal megaphone menu message-circle message-square
messages-square mic minimize minimize-2 minus monitor moon mouse-pointer move navigation network notebook package
package-check palette panel-left panel-right paperclip pause pen pen-line pencil percent phone piggy-bank pin plane play plug
plus power printer puzzle qr-code quote radio receipt redo redo-2 refresh-ccw refresh-cw repeat reply rocket rotate-ccw
rotate-cw route rows-3 rss ruler save scale scan search send server settings settings-2 share share-2 sheet shield
shield-check ship shirt shopping-bag shopping-basket shopping-cart shuffle signal skip-back skip-forward sliders-horizontal
sliders-vertical smartphone snowflake sparkle sparkles speaker square square-check square-pen square-terminal star star-half
store sun sunrise sunset table table-2 table-properties tablet tag tags target terminal test-tube text-cursor-input
thermometer thumbs-down thumbs-up ticket timer toggle-left toggle-right trash tree-pine trending-down trending-up triangle
trophy truck tv type umbrella underline undo undo-2 upload user user-check user-cog user-minus user-plus user-round user-x
users users-round utensils variable video wallet wand wand-sparkles warehouse watch wifi wind workflow wrench x zap zoom-in
zoom-out circle-arrow-right square-dashed-mouse-pointer panels-top-left app-window calendar-clock hand-coins handshake
id-card list-tree milestone notebook-pen picture-in-picture rectangle-horizontal sticky-note text-search swatch-book
step-forward gallery-vertical-end library-big circle-exclamation-point circle-question-mark triangle-exclamation-point
octagon-exclamation-point face-slightly-smiling face-grinning text-align-center text-align-start text-align-end
arrow-left-right panel-bottom panel-left-close list-filter-plus link-off list-sort-ascending list-sort-descending trash-off
clock-3 grid-3x2 exclamation-mark question-mark scan-face fingerprint-pattern
"""

def num(v):
    s = ("%.3f" % v).rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s

def to_path(tag, a):
    if tag == "path":
        return Path(a["d"])
    if tag == "circle":
        return Path(Circle(float(a["cx"]), float(a["cy"]), float(a["r"])))
    if tag == "ellipse":
        return Path(Ellipse(float(a["cx"]), float(a["cy"]), float(a["rx"]), float(a["ry"])))
    if tag == "rect":
        rx = float(a.get("rx", a.get("ry", 0)))
        ry = float(a.get("ry", rx))
        return Path(Rect(float(a.get("x", 0)), float(a.get("y", 0)), float(a["width"]), float(a["height"]), rx, ry))
    if tag == "line":
        return Path("M%s %sL%s %s" % (a["x1"], a["y1"], a["x2"], a["y2"]))   # Path(Line(...)) has no starting point
    if tag == "polyline":
        return Path(Polyline(a["points"]))
    if tag == "polygon":
        return Path(Polygon(a["points"]))
    raise ValueError(tag)

def encode(path):
    out = []
    for seg in path:
        if isinstance(seg, Move):
            out.append("M%s %s" % (num(seg.end.x), num(seg.end.y)))
        elif isinstance(seg, Close):
            out.append("Z")
        elif isinstance(seg, L2):
            out.append("L%s %s" % (num(seg.end.x), num(seg.end.y)))
        elif isinstance(seg, CubicBezier):
            out.append("C%s %s %s %s %s %s" % tuple(num(v) for v in (seg.control1.x, seg.control1.y, seg.control2.x, seg.control2.y, seg.end.x, seg.end.y)))
        elif isinstance(seg, QuadraticBezier):
            s, c, e = seg.start, seg.control, seg.end
            c1 = (s.x + 2 / 3 * (c.x - s.x), s.y + 2 / 3 * (c.y - s.y))
            c2 = (e.x + 2 / 3 * (c.x - e.x), e.y + 2 / 3 * (c.y - e.y))
            out.append("C%s %s %s %s %s %s" % tuple(num(v) for v in (c1[0], c1[1], c2[0], c2[1], e.x, e.y)))
        elif isinstance(seg, Arc):
            for cub in seg.as_cubic_curves():
                out.append("C%s %s %s %s %s %s" % tuple(num(v) for v in (cub.control1.x, cub.control1.y, cub.control2.x, cub.control2.y, cub.end.x, cub.end.y)))
        else:
            raise ValueError(type(seg))
    return "".join(out)

def main():
    nodes = json.load(open(sys.argv[1]))
    names = sorted(set(ICONS.split()))
    lines, missing = [], []
    for n in names:
        if n not in nodes:
            missing.append(n)
            continue
        parts = [encode(to_path(tag, attrs)) for tag, attrs in nodes[n]]
        lines.append(n + "\t" + "".join(parts))
    with open(sys.argv[2], "w") as f:
        f.write("# Lucide icons (https://lucide.dev), ISC licence, see LICENSE-lucide.txt. Generated by tools/make_icons.py\n")
        f.write("\n".join(lines) + "\n")
    print(len(lines), "icons;", "missing:", " ".join(missing))

main()
