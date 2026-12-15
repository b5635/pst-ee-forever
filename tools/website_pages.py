# SPDX-License-Identifier: GPL-2.0-or-later
# Splits the one-page site into a landing page plus two deep sub-pages.
#   python -I tools/website_pages.py
# Reads docs/index.html, lifts the <section id="compare"> and <section id="gameplay"> blocks
# into compare.html and gameplay.html (shared header/footer, nav, sprite-animation section),
# and rewrites index.html: those two sections become teasers, a Shorts section goes in before
# the footer, and the nav points at the new pages. Idempotent: index is only touched when it
# still carries the full sections.
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, "docs")

SHORTS = [
    ("Tl6QsnAJjfI", "PST:EE Forever beta trailer"),
    ("_zjyLkb55OQ", "What if Planescape Torment had Baldur's Gate 3 combat?"),
    ("wi5b9JIyea0", "Planescape Torment, but high resolution"),
    ("4Vi0npYPT44", "Spells with dynamic lights and fluid animation"),
    ("Jecto2J84dk", "Light casting shadows and sun shadows"),
    ("LeBOyU9dYSU", "What if Planescape Torment was fully voiced?"),
    ("tAdvb-4W1hY", "Reading the journal out loud as you play"),
]

EFFECTS = [
    ("fire_ice", "S056FEXP", "Fire and Ice, at its fullest",
     "An emitter: the run-time lighting pass adds bloom and light from these exact pixels."),
    ("ice_missile", "S056ICBM", "The ice half of the same family",
     "A missile in flight: alpha rebuilt so the trail stays translucent instead of blocky."),
    ("ice_trail", "S056ITRL", "Solid ice keeps its edge",
     "On the no-glow list with blades and trap darts: crisp outline, never a soft halo."),
    ("fire_burst", "S056FRBL", "The burst that opens the spell",
     "Light and transparency together; the cycle's duration and position are untouched."),
]

SPRITES = [
    ("tno_fist", "The Nameless One, fists", "attack cycle, raw BAM frames over the deployed .HDS"),
    ("annah_leap", "Annah's leap", "the 49 px jump the shadow has to follow"),
    ("ignus", "Ignus", "the party's own light source, frame by frame"),
    ("tno_run", "The Nameless One, running", "the walk-and-run cycle the interpolation smooths"),
    ("fire_ice", "Fire and Ice", "the explosion at its fullest, original cells over upscaled ones"),
]

NAV = """<nav class="main" id="mainnav">
        <a href="index.html#features">Features</a>
        <a href="compare.html">Compare</a>
        <a href="gameplay.html">Gameplay</a>
        <a href="index.html#tech">Technical</a>
        <a href="index.html#download">Download</a>
        <a class="btn btn-gold" href="index.html#download">Download</a>
      </nav>"""

HEAD = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title} - PST:EE Forever</title>
<meta name="description" content="{desc}">
<link rel="canonical" href="https://b5635.github.io/pst-ee-forever/{page}">
<meta property="og:title" content="{title} - PST:EE Forever">
<meta property="og:description" content="{desc}">
<meta property="og:image" content="assets/img/hero/og.jpg">
<meta property="og:type" content="website">
<meta name="theme-color" content="#0d0b09">
<link rel="icon" href="assets/img/favicon.ico">
<link rel="stylesheet" href="assets/css/site.css">
</head>
<body class="{body}">
"""


def block(src, start):
    i = src.index(start)
    j = src.index("</section>", i) + len("</section>")
    return src[i:j]


def main():
    idx = open(os.path.join(DOCS, "index.html"), encoding="utf-8").read()

    header = idx[idx.index("<header"):idx.index("</header>") + len("</header>")]
    footer = idx[idx.index("<footer"):idx.index("</footer>") + len("</footer>")]
    header = re.sub(r'<nav class="main".*?</nav>', NAV, header, flags=re.S)
    # the gallery and the video grid live on the sub-pages now: lift them from there when
    # they exist (index only carries teasers after the first run)
    cmp_path, gp_path = os.path.join(DOCS, "compare.html"), os.path.join(DOCS, "gameplay.html")
    cmp_src = open(cmp_path, encoding="utf-8").read() if os.path.exists(cmp_path) else idx
    gp_src = open(gp_path, encoding="utf-8").read() if os.path.exists(gp_path) else idx
    compare = block(cmp_src, '<section id="compare"')
    compare = compare.replace("<h4>Spell effects</h4>", '<h4 id="eff-ingame">Spell effects</h4>', 1)
    gameplay = block(gp_src, '<section id="gameplay"')

    effects_sec = """<section id="effects-process" class="alt">
  <div class="wrap">
    <div class="reveal">
      <div class="kicker">Spell effects &middot; the process</div>
      <h2>Detail without losing the energy</h2>
      <p class="lede">Every effect combines light, motion and transparency. The image improves while its
        duration and its exact place in the fight stay unchanged - the mod never touches timing.</p>
    </div>
    <div class="stat-strip reveal">
      <div class="stat"><b>237</b><span>effect BAMs upscaled</span></div>
      <div class="stat"><b>&times;4</b><span>SeedVR2, offline</span></div>
      <div class="stat"><b>2</b><span>lists: glow vs solid</span></div>
      <div class="stat"><b>0</b><span>ticks of timing changed</span></div>
    </div>
    <div class="steps reveal">
      <div class="step"><b>01</b><h3>SeedVR &times;4</h3><p>Each source frame is enlarged and given back
        readable detail, one frame at a time so fast limbs and flames do not smear.</p></div>
      <div class="step"><b>02</b><h3>Alpha rebuilt</h3><p>Transparency is treated on its own: a
        premultiplied matte, cleaned edges and a darkened rim keep glows and soft edges crisp.</p></div>
      <div class="step"><b>03</b><h3>Per-asset rules</h3><p>Two lists decide the rest: emitters light the
        scene and bloom; solid blades, darts and gears keep their outline and never glow.</p></div>
    </div>
    <div class="reveal">
      <div class="kicker">Same frame &middot; before and after</div>
      <h2>Each asset treated case by case</h2>
      <p class="lede">One spell ships as a family of assets, and a bright projectile, a transparent symbol
        and a ground placement do not share the same problems. Every retained file is reviewed in game,
        not just on a clean background - the gallery's spell-effects slider below is the same scene with
        the pass on and off.</p>
    </div>
    <div class="eff-grid">
""" + "\n".join(
        f"""      <figure class="eff-card reveal">
        <img src="assets/img/effects/{tag}.png" alt="{cap}: vanilla pixel grid next to the upscaled frame" loading="lazy">
        <figcaption><b>{res}</b> &middot; {cap}<br>{note}</figcaption>
      </figure>""" for tag, res, cap, note in EFFECTS) + """
    </div>
  </div>
</section>
"""

    sprite_sec = """<section id="sprites">
  <div class="wrap">
    <div class="reveal">
      <div class="kicker">Raw files, not renders</div>
      <h2>The sprites themselves, original over HD</h2>
      <p class="lede">Every frame below is the game's own BAM file on top and the .HDS the mod deploys
        underneath, at the same size and anchor: the pixel grid of the original next to the upscaled
        art, frame by frame, looping. The floor shadow is left out of both halves on purpose - in game
        the lighting module draws it, not the sprite.</p>
    </div>
    <div class="spr-grid">
""" + "\n".join(
        f"""      <figure class="spr-card reveal">
        <div class="frame player">
          <video muted loop playsinline preload="metadata" aria-label="{cap} - original over HD">
            <source src="assets/video/{tag}.mp4" type="video/mp4">
          </video>
          <button class="playbtn" aria-label="Play">&#9654;</button>
          <div class="ctrl"><button data-act="pause">Pause</button><button data-act="play">Play</button></div>
        </div>
        <figcaption><h3>{cap}</h3><p class="lede">{sub}.</p></figcaption>
      </figure>""" for tag, cap, sub in SPRITES) + """
    </div>
  </div>
</section>
"""

    shorts_sec = """<section id="shorts" class="alt">
  <div class="wrap">
    <div class="reveal">
      <div class="kicker">Sixty seconds each</div>
      <h2>Shorts from the capture rig</h2>
      <p class="lede">Vertical clips cut from the same recordings - every one of them the installed
        game, mod on. Click a cover to load the player here; nothing loads until you ask.</p>
    </div>
    <div class="shorts reveal">
""" + "\n".join(
        f"""      <button class="short" data-vid="{vid}" data-title="{title}">
        <img src="https://i.ytimg.com/vi/{vid}/oar2.jpg" alt="{title}" loading="lazy">
        <span class="playbtn">&#9654;</span>
        <span class="stitle">{title}</span>
      </button>""" for vid, title in SHORTS) + """
    </div>
  </div>
</section>
"""

    def subpage(title, desc, page, body, sections):
        h = HEAD.format(title=title, desc=desc, page=page, body=body)
        return (h + header + """<main>
  <section class="subhero">
    <div class="wrap">
      <div class="kicker">PST:EE Forever</div>
      <h1 class="title">""" + title + """</h1>
      <p class="tagline">""" + desc + """</p>
      <p><a class="btn" href="index.html">Back to the landing page</a></p>
    </div>
  </section>
""" + sections + """</main>
""" + footer + """<script src="assets/js/site.js" defer></script>
</body>
</html>
""")

    open(os.path.join(DOCS, "compare.html"), "w", encoding="utf-8").write(subpage(
        "Compare", "Vanilla next to the mod: the effect pipeline, draggable sliders, synced clips and the raw sprite files, frame by frame.",
        "compare.html", "sub", effects_sec + sprite_sec + compare))
    open(os.path.join(DOCS, "gameplay.html"), "w", encoding="utf-8").write(subpage(
        "Gameplay", "Recorded from the installed game: exploration, spellcasting, turn-based fights and the lighting they cast.",
        "gameplay.html", "sub", gameplay + shorts_sec))

    if 'id="shorts"' not in idx:
        teaser_compare = """<section id="compare-teaser">
  <div class="wrap">
    <div class="reveal">
      <div class="kicker">Interactive gallery</div>
      <h2>Before / after, side by side</h2>
      <p class="lede">Drag the handle on any picture, play the clips: same scene, same frame, captured from the
        installed game with the mod on and off. The full gallery - thirty-plus pairs, the raw sprite strips and the
        animated wipes - lives on its own page.</p>
    </div>
    <div class="grid2 reveal">
      <div>
        <div class="ba" data-ba>
          <img class="img-after" src="assets/img/areas/hivenight_enh.jpg" alt="The Hive at night with HD art and dynamic lighting" loading="lazy">
          <div class="top"><img src="assets/img/areas/hivenight_van.jpg" alt="The Hive at night, vanilla" loading="lazy"></div>
          <span class="tag l">Vanilla</span><span class="tag r">HD + Lighting</span>
          <div class="handle"></div>
          <input type="range" min="0" max="100" value="50" aria-label="Compare vanilla and enhanced">
        </div>
        <p class="cap"><b>The Hive, night.</b> Same save, same position, both builds.</p>
      </div>
      <div>
        <div class="ba" data-ba>
          <img class="img-after" src="assets/img/compare/hd_sprites_after.jpg" alt="Creature sprites, upscaled" loading="lazy">
          <div class="top"><img src="assets/img/compare/hd_sprites_before.jpg" alt="Creature sprites, original" loading="lazy"></div>
          <span class="tag l">Original</span><span class="tag r">HD</span>
          <div class="handle"></div>
          <input type="range" min="0" max="100" value="50" aria-label="Compare original and upscaled sprites">
        </div>
        <p class="cap"><b>Creature sprites.</b> The same frame, upscaled and edge-cleaned.</p>
      </div>
    </div>
    <p class="reveal"><a class="btn btn-gold" href="compare.html">Open the compare gallery</a></p>
  </div>
</section>
"""
        teaser_gameplay = """<section id="gameplay-teaser" class="alt">
  <div class="wrap">
    <div class="reveal">
      <div class="kicker">Recorded from the installed game</div>
      <h2>Gameplay</h2>
      <p class="lede">Three of the recordings - the rest, plus the vertical Shorts, on the gameplay page.</p>
    </div>
    <div class="vgrid reveal">
""" + "\n".join(
            f"""      <div class="frame" data-modal="assets/video/{v}.mp4" data-caption="{c}" style="cursor:pointer">
        <img src="assets/img/hero/{v}_poster.jpg" alt="{c}" loading="lazy">
      </div>""" for v, c in [("hero_night", "<b>Ignus in the Hive.</b> Night melee under firelight."),
                             ("combat_turnbased", "<b>Turn-based combat.</b> Initiative cards, turns and combat text."),
                             ("lighting_spells_night", "<b>Spells at night.</b> Glow and bloom over the street.")]) + """
    </div>
    <p class="reveal"><a class="btn btn-gold" href="gameplay.html">Open the gameplay page</a></p>
  </div>
</section>
"""
        idx = idx.replace(compare, teaser_compare).replace(gameplay, teaser_gameplay)
        # the landing page carries four of them, next to the gameplay teaser: trailer,
        # resolution, spell lighting, combat - the four things the page above sells
        idx_shorts = shorts_sec.replace(
            '<div class="kicker">Sixty seconds each</div>',
            '<div class="kicker">Sixty seconds each</div>', 1)
        keep = ("Tl6QsnAJjfI", "wi5b9JIyea0", "4Vi0npYPT44", "_zjyLkb55OQ")
        import re as _re
        for m in _re.finditer(r'      <button class="short".*?</button>\n', idx_shorts, _re.S):
            if not any(v in m.group(0) for v in keep):
                idx_shorts = idx_shorts.replace(m.group(0), "")
        idx_shorts = idx_shorts.replace(
            "game, mod on. Click a cover to load the player here; nothing loads until you ask.</p>",
            "game, mod on. Click a cover to load the player here; nothing loads until you ask.\n"
            "        The other three live on the gameplay page.</p>")
        idx_shorts = idx_shorts.replace('  </div>\n</section>\n',
                                         '    <p class="reveal"><a class="btn" href="gameplay.html">All seven on the gameplay page</a></p>\n  </div>\n</section>\n', 1)
        idx = idx.replace("<!-- ================= TECH ================= -->", idx_shorts + "\n<!-- ================= TECH ================= -->", 1)
        idx = re.sub(r'<nav class="main".*?</nav>', NAV, idx, flags=re.S)
        open(os.path.join(DOCS, "index.html"), "w", encoding="utf-8").write(idx)
        print("index split into teasers + shorts")
    print("compare.html and gameplay.html written")
    sys.exit(0)


if __name__ == "__main__":
    main()