#!/usr/bin/env python3
"""Generates the built-in location art (art/locations/NN.svg).

Original, deliberately simple flat illustrations: one scene per location on
a 480x216 canvas (the top part of a board tile).  Run it again after
changing a scene."""
import os

W, H, GROUND = 480, 216, 176

def sky(top, bottom, ground):
    return f'''<defs><linearGradient id="sky" x1="0" y1="0" x2="0" y2="1">
<stop offset="0" stop-color="{top}"/><stop offset="1" stop-color="{bottom}"/>
</linearGradient></defs>
<rect width="{W}" height="{H}" fill="url(#sky)"/>
<circle cx="70" cy="48" r="70" fill="#ffffff" opacity=".12"/>
<circle cx="410" cy="30" r="46" fill="#ffffff" opacity=".10"/>
<rect y="{GROUND}" width="{W}" height="{H-GROUND}" fill="{ground}"/>
<rect y="{GROUND}" width="{W}" height="4" fill="#000" opacity=".08"/>'''

def stall(x, w, stripes, body="#8a5a36"):
    s = f'<rect x="{x+8}" y="110" width="{w-16}" height="{GROUND-110}" fill="{body}"/>'
    s += f'<rect x="{x+4}" y="96" width="6" height="{GROUND-96}" fill="#5b3a22"/>'
    s += f'<rect x="{x+w-10}" y="96" width="6" height="{GROUND-96}" fill="#5b3a22"/>'
    n = 6
    for i in range(n):
        c = stripes[i % 2]
        sx = x + i * w / n
        s += f'<path d="M{sx:.1f} 76 h{w/n:.1f} v24 q{-w/n/2:.1f} 12 {-w/n:.1f} 0z" fill="{c}"/>'
    s += f'<rect x="{x}" y="70" width="{w}" height="8" rx="3" fill="#5b3a22"/>'
    return s

def crate(x, y, w, h):
    s = f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="3" fill="#b07a45"/>'
    for i in range(1, 3):
        s += f'<rect x="{x}" y="{y + i*h/3 - 2:.1f}" width="{w}" height="3" fill="#8a5a30"/>'
    return s

def dome(cx, base, r, color="#3f7fa3"):
    return (f'<path d="M{cx-r} {base} a{r} {r} 0 0 1 {2*r} 0z" fill="{color}"/>'
            f'<rect x="{cx-2}" y="{base-r-16}" width="4" height="16" fill="#d9b44a"/>'
            f'<circle cx="{cx}" cy="{base-r-18}" r="5" fill="#d9b44a"/>')

def minaret(x, top, color="#efe6d4"):
    return (f'<rect x="{x-7}" y="{top}" width="14" height="{GROUND-top}" fill="{color}"/>'
            f'<rect x="{x-10}" y="{top+30}" width="20" height="6" fill="#c9b48f"/>'
            f'<path d="M{x-7} {top} L{x} {top-26} L{x+7} {top}z" fill="#3f7fa3"/>')

def building(x, w, h, color="#efe6d4"):
    return f'<rect x="{x}" y="{GROUND-h}" width="{w}" height="{h}" fill="{color}"/>'

def gem(cx, cy, s, color, dark):
    return (f'<path d="M{cx-s} {cy-s*0.3} L{cx-s*0.5} {cy-s} L{cx+s*0.5} {cy-s} '
            f'L{cx+s} {cy-s*0.3} L{cx} {cy+s}z" fill="{color}"/>'
            f'<path d="M{cx-s} {cy-s*0.3} L{cx+s} {cy-s*0.3} L{cx} {cy+s}z" fill="{dark}"/>'
            f'<path d="M{cx-s*0.5} {cy-s} L{cx} {cy-s*0.3} L{cx+s*0.5} {cy-s}z" '
            f'fill="#fff" opacity=".35"/>')

SCENES = {
    1: ("#f3d9b1", "#e7b886", "#a8875f",  # Wainwright
        '<circle cx="330" cy="120" r="50" fill="none" stroke="#6b4423" stroke-width="10"/>'
        + "".join(f'<line x1="330" y1="120" x2="{330+50*c:.1f}" y2="{120+50*s:.1f}" '
                  f'stroke="#6b4423" stroke-width="5"/>'
                  for c, s in [(1,0),(0.5,0.87),(-0.5,0.87),(-1,0),(-0.5,-0.87),(0.5,-0.87)])
        + '<circle cx="330" cy="120" r="9" fill="#6b4423"/>'
        '<path d="M110 112 h130 l-18 44 h-96z" fill="#c0723b"/>'
        '<path d="M110 112 h130 l-4 10 h-122z" fill="#9c5a2c"/>'
        '<line x1="236" y1="120" x2="290" y2="96" stroke="#6b4423" stroke-width="7" stroke-linecap="round"/>'
        '<circle cx="138" cy="160" r="16" fill="#3b2a1c"/><circle cx="138" cy="160" r="6" fill="#a8875f"/>'
        '<rect x="200" y="152" width="6" height="24" fill="#6b4423"/>'),
    2: ("#f6d5cc", "#e8aa9b", "#9b6b5a",  # Fabric warehouse
        building(80, 320, 120, "#e9d8bf")
        + '<rect x="200" y="96" width="80" height="80" fill="#6b3b2a"/>'
        + "".join(f'<rect x="{x}" y="{y}" width="120" height="26" rx="13" fill="{c}"/>'
                  f'<ellipse cx="{x+12}" cy="{y+13}" rx="8" ry="12" fill="#7a1f1a"/>'
                  for x, y, c in [(70,150,"#c0392b"),(150,150,"#d6513f"),(110,124,"#b5312a"),
                                  (260,150,"#c0392b"),(300,124,"#d6513f")])),
    3: ("#d8ecd2", "#a9d39c", "#7d8f5b",  # Spice warehouse
        "".join(f'<path d="M{x} 176 q-10-60 10-70 h{w-20} q20 10 10 70z" fill="#c9a66b"/>'
                f'<ellipse cx="{x+w/2:.0f}" cy="108" rx="{w/2-6:.0f}" ry="12" fill="#a07f48"/>'
                f'<path d="M{x+8} 108 q{w/2-8:.0f} -40 {w-16} 0z" fill="{c}"/>'
                for x, w, c in [(70,100,"#2e8b57"),(190,110,"#3fa66a"),(320,96,"#277a4b")])
        + '<path d="M250 150 l40 -16 l6 10 l-40 16z" fill="#8a5a30"/>'),
    4: ("#fbeec0", "#f2d47e", "#a88c4a",  # Fruit warehouse
        crate(80, 120, 120, 56) + crate(280, 120, 120, 56) + crate(180, 80, 120, 56)
        + "".join(f'<ellipse cx="{x}" cy="{y}" rx="16" ry="12" fill="#f1c40f"/>'
                  f'<ellipse cx="{x-4}" cy="{y-4}" rx="5" ry="3" fill="#fff" opacity=".5"/>'
                  for x, y in [(110,116),(140,112),(170,116),(310,116),(345,112),(375,116),
                               (215,76),(245,72),(275,76)])),
    5: ("#dde7f4", "#b2c6e3", "#7d8aa1",  # Post office
        '<rect x="120" y="60" width="240" height="140" rx="10" fill="#fdf8ec"/>'
        '<path d="M120 66 L240 140 L360 66" fill="none" stroke="#c9b48f" stroke-width="8"/>'
        '<rect x="300" y="78" width="44" height="52" fill="#c0392b"/>'
        '<rect x="306" y="84" width="32" height="40" fill="none" stroke="#fdf8ec" stroke-width="3" stroke-dasharray="4 3"/>'
        '<circle cx="180" cy="168" r="22" fill="none" stroke="#2f78c4" stroke-width="5"/>'
        '<path d="M164 168 h32" stroke="#2f78c4" stroke-width="4"/>'),
    6: ("#f2e1c8", "#dcb98b", "#a08259",  # Caravansery
        building(90, 300, 130, "#e3cfa9")
        + '<path d="M190 176 v-70 a50 50 0 0 1 100 0 v70z" fill="#5b3a22"/>'
        + '<rect x="90" y="40" width="300" height="10" fill="#c9a66b"/>'
        + "".join(f'<rect x="{x}" y="{y}" width="44" height="62" rx="5" fill="#fdf8ec" '
                  f'stroke="#8a5a30" stroke-width="3" transform="rotate({r} {x+22} {y+31})"/>'
                  for x, y, r in [(150,112,-14),(218,104,0),(286,112,14)])),
    7: ("#cfeaf2", "#9fd3e2", "#8fa7a8",  # Fountain
        '<ellipse cx="240" cy="168" rx="150" ry="22" fill="#6f8f95"/>'
        '<ellipse cx="240" cy="160" rx="140" ry="18" fill="#5fb0d8"/>'
        '<rect x="228" y="80" width="24" height="84" fill="#d8d2c4"/>'
        '<ellipse cx="240" cy="82" rx="54" ry="10" fill="#d8d2c4"/>'
        + "".join(f'<path d="M240 70 q{d} -40 {2*d} 80" fill="none" stroke="#2f9fd6" '
                  f'stroke-width="5" stroke-linecap="round"/>'
                  for d in (-70, -40, 40, 70))
        + '<path d="M240 74 v-34" stroke="#2f9fd6" stroke-width="6" stroke-linecap="round"/>'),
    8: ("#4a4566", "#2d2a40", "#3a3248",  # Black market
        stall(110, 260, ["#3a2f55", "#5a4a7a"], body="#2b2236")
        + '<line x1="240" y1="78" x2="240" y2="98" stroke="#c9b48f" stroke-width="3"/>'
        + '<circle cx="240" cy="110" r="22" fill="#f5c542" opacity=".25"/>'
        + '<rect x="230" y="98" width="20" height="26" rx="6" fill="#f5c542"/>'
        + gem(180, 150, 18, "#2f78c4", "#1d4f87") + gem(300, 150, 18, "#2f78c4", "#1d4f87")
        + gem(240, 156, 14, "#4a94e0", "#2f78c4")),
    9: ("#f4e2cf", "#e3bf98", "#9a7656",  # Tea house
        '<ellipse cx="200" cy="130" rx="70" ry="50" fill="#c0723b"/>'
        '<path d="M262 118 q50 -10 60 -40 l8 4 q-6 40 -56 56z" fill="#c0723b"/>'
        '<path d="M136 110 q-40 0 -36 30 q4 26 40 26" fill="none" stroke="#9c5a2c" stroke-width="10"/>'
        '<ellipse cx="200" cy="82" rx="34" ry="10" fill="#9c5a2c"/>'
        '<circle cx="200" cy="68" r="8" fill="#9c5a2c"/>'
        '<path d="M150 120 h100" stroke="#f1c40f" stroke-width="6"/>'
        + "".join(f'<path d="M{x} 128 q-6 26 4 46 h24 q10 -20 4 -46z" fill="#b8402e" opacity=".85"/>'
                  f'<path d="M{x} 128 h32" stroke="#fdf8ec" stroke-width="3"/>'
                  for x in (320, 370))),
    10: ("#f7e3c6", "#ecc690", "#a88a5e",  # Small market
         stall(140, 200, ["#c0392b", "#fdf8ec"])
         + crate(160, 140, 60, 36) + crate(260, 140, 60, 36)
         + '<circle cx="190" cy="132" r="10" fill="#2e8b57"/><circle cx="290" cy="132" r="10" fill="#f1c40f"/>'),
    11: ("#f5e6cc", "#e6c48e", "#a88a5e",  # Large market
         stall(40, 190, ["#2f78c4", "#fdf8ec"]) + stall(250, 190, ["#c0392b", "#fdf8ec"])
         + '<path d="M20 30 q110 40 220 0 q110 40 220 0" fill="none" stroke="#5b3a22" stroke-width="2"/>'
         + "".join(f'<path d="M{x} {30+14*abs(((x-20)%220)/110-1)-14:.0f} l8 14 l8 -14z" fill="{c}"/>'
                   for x, c in [(50,"#c0392b"),(90,"#f1c40f"),(130,"#2e8b57"),(170,"#2f78c4"),
                                (270,"#c0392b"),(310,"#f1c40f"),(350,"#2e8b57"),(390,"#2f78c4")])
         + crate(70, 140, 50, 36) + crate(150, 140, 50, 36) + crate(280, 140, 50, 36) + crate(360, 140, 50, 36)),
    12: ("#dfe3ea", "#b8c0cf", "#7f8794",  # Police station
         building(110, 260, 110, "#e8e2d4")
         + '<path d="M100 66 L240 30 L380 66z" fill="#8f99a8"/>'
         + "".join(f'<rect x="{x}" y="70" width="14" height="96" fill="#cfc7b6"/>'
                   for x in (130, 180, 286, 336))
         + '<rect x="214" y="110" width="52" height="66" fill="#4a5568"/>'
         + '<path d="M240 74 l7 14 l15 2 l-11 10 l3 15 l-14 -7 l-14 7 l3 -15 l-11 -10 l15 -2z" fill="#d9b44a"/>'),
    13: ("#f6dcc6", "#eab48e", "#a7806a",  # Sultan's palace
         building(80, 320, 90, "#f1e6d2")
         + dome(240, 86, 56, "#c0392b")
         + '<rect x="184" y="84" width="112" height="10" fill="#d9b44a"/>'
         + "".join(f'<rect x="{x}" y="60" width="26" height="116" fill="#e8dcc4"/>'
                   f'<path d="M{x} 60 l13 -24 l13 24z" fill="#c0392b"/>' for x in (86, 368))
         + "".join(f'<path d="M{x} 176 v-34 a14 14 0 0 1 28 0 v34z" fill="#8a5a36"/>'
                   for x in (140, 226, 312))),
    14: ("#e1eef5", "#b6d4e6", "#8d9ea8",  # Small mosque
         building(150, 180, 70, "#efe6d4") + dome(240, 106, 50) + minaret(360, 60)
         + '<path d="M226 176 v-30 a14 14 0 0 1 28 0 v30z" fill="#5b7f95"/>'),
    15: ("#e4e6f4", "#b9bfe2", "#8f93a8",  # Great mosque
         building(90, 300, 80, "#efe6d4") + dome(240, 96, 70)
         + dome(140, 100, 26) + dome(340, 100, 26)
         + minaret(70, 34) + minaret(410, 34)
         + "".join(f'<path d="M{x} 176 v-28 a12 12 0 0 1 24 0 v28z" fill="#5b7f95"/>'
                   for x in (180, 228, 276))),
    16: ("#f5d9df", "#e6a9b5", "#9a7080",  # Gemstone dealer
         '<rect x="150" y="150" width="180" height="26" rx="6" fill="#6b3b2a"/>'
         '<rect x="140" y="140" width="200" height="14" rx="4" fill="#8a5a36"/>'
         + gem(240, 82, 52, "#d6304a", "#9c1c33")
         + '<path d="M160 40 l4 10 l10 4 l-10 4 l-4 10 l-4 -10 l-10 -4 l10 -4z" fill="#fff" opacity=".8"/>'
         + '<path d="M318 60 l3 7 l7 3 l-7 3 l-3 7 l-3 -7 l-7 -3 l7 -3z" fill="#fff" opacity=".8"/>'),
    17: ("#ecdccf", "#cfae95", "#86705e",  # Roasting plant
         '<rect x="300" y="20" width="26" height="90" fill="#6d5a4c"/>'
         '<circle cx="318" cy="16" r="14" fill="#bbb" opacity=".6"/><circle cx="336" cy="0" r="18" fill="#bbb" opacity=".45"/>'
         '<rect x="140" y="80" width="200" height="70" rx="35" fill="#4a3426"/>'
         '<rect x="150" y="96" width="180" height="8" fill="#6b4c38"/>'
         '<circle cx="240" cy="115" r="16" fill="#d9b44a"/>'
         '<rect x="160" y="150" width="10" height="26" fill="#3b2a1c"/><rect x="310" y="150" width="10" height="26" fill="#3b2a1c"/>'
         + "".join(f'<ellipse cx="{x}" cy="{y}" rx="9" ry="6" fill="#5a3a22" transform="rotate(25 {x} {y})"/>'
                   f'<path d="M{x-6} {y} q6 -4 12 0" stroke="#3b2a1c" stroke-width="1.5" fill="none"/>'
                   for x, y in [(80,166),(100,170),(90,156),(380,166),(400,170),(390,158)])),
    18: ("#e6e0f2", "#c4b7e0", "#8d84a3",  # Guild hall
         building(110, 260, 120, "#ece3d0")
         + '<path d="M100 60 L240 26 L380 60z" fill="#6c5a8f"/>'
         + '<rect x="200" y="74" width="80" height="86" fill="#6c5a8f"/>'
         + '<path d="M200 160 l40 -16 l40 16z" fill="#4d3f6b"/>'
         + '<circle cx="240" cy="108" r="20" fill="#d9b44a"/>'
         + '<circle cx="240" cy="108" r="12" fill="none" stroke="#8a6d1f" stroke-width="3"/>'
         + "".join(f'<rect x="{x}" y="86" width="30" height="40" rx="15" fill="#4a5568"/>'
                   for x in (130, 320))),
    19: ("#f1dcc0", "#ddb382", "#9a7a55",  # Tavern
         '<rect x="150" y="76" width="96" height="100" rx="10" fill="#d9a441"/>'
         '<path d="M246 96 q40 0 40 30 q0 30 -40 30" fill="none" stroke="#b07f25" stroke-width="12"/>'
         '<path d="M144 82 q8 -22 30 -16 q10 -18 32 -8 q20 -12 36 8 q12 4 4 16z" fill="#fdf8ec"/>'
         + "".join(f'<rect x="{x}" y="86" width="6" height="84" fill="#b07f25"/>' for x in (172, 196, 220))
         + '<rect x="310" y="110" width="12" height="66" fill="#5b3a22"/><rect x="420" y="110" width="12" height="66" fill="#5b3a22"/>'
         + "".join(f'<rect x="{x}" y="118" width="20" height="16" fill="{c}"/>'
                   for x, c in [(318,"#c0392b"),(338,"#fdf8ec"),(358,"#c0392b"),(378,"#fdf8ec"),(398,"#c0392b")])),
    20: ("#efdccc", "#d5b096", "#8d6d58",  # Coffee house
         '<ellipse cx="220" cy="164" rx="100" ry="14" fill="#fdf8ec"/>'
         '<path d="M150 96 h140 q-6 64 -70 70 q-64 -6 -70 -70z" fill="#fdf8ec"/>'
         '<ellipse cx="220" cy="96" rx="70" ry="12" fill="#5a3a22"/>'
         '<path d="M288 106 q34 0 30 24 q-4 20 -36 18" fill="none" stroke="#fdf8ec" stroke-width="9"/>'
         '<path d="M150 112 h140" stroke="#2f78c4" stroke-width="5"/>'
         + "".join(f'<path d="M{x} 78 q-12 -14 0 -28 q12 -14 0 -28" fill="none" stroke="#fff" '
                   f'stroke-width="5" stroke-linecap="round" opacity=".7"/>' for x in (196, 222, 248))
         + '<path d="M350 176 l10 -60 h40 l10 60z" fill="#b5651d"/>'
         '<rect x="398" y="128" width="46" height="8" rx="4" fill="#5b3a22"/>'),
}

def main():
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "locations")
    os.makedirs(out, exist_ok=True)
    for loc, (top, bottom, ground, scene) in SCENES.items():
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{2*W}" height="{2*H}" '
               f'viewBox="0 0 {W} {H}">' + sky(top, bottom, ground) + scene + '</svg>\n')
        with open(os.path.join(out, f"{loc:02d}.svg"), "w") as f:
            f.write(svg)

if __name__ == "__main__":
    main()
