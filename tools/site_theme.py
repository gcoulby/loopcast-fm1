#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The firmware's own look for the site fm1-base's make_site.py writes: run on its output after it.

  tools/site_theme.py SITE_DIR NAME [--theme app/site/theme.json]

NAME is fm1.toml's name in lower case (the package is SITE_DIR/firmware/NAME-VERSION.fwsc).

- Every page is dark, in the firmware's own screen colours (the theme file; defaults below).
- The front page and the manual use Barlow, which the site serves in fonts/.
- The manual gets a sidebar of its sections that stays in view, VitePress style. On a narrow screen it opens from a
  Contents button.
- {{VERSION}} and {{PKG}} in the manual become the version and the package's file name, as make_site.py does for
  the front page.

The installer and the emulator already have a dark palette behind data-theme="dark". This turns it on and gives it
the firmware's colours.

The theme file (JSON, every key optional):
  {"bg": "#0b0b0e", "panel": "#131317", "raise": "#1b1b20", "rule": "#2a2a31", "ink": "#e9e4da",
   "muted": "#a29e96", "accent": "#f0a830", "accent2": "#3cc8b4", "accent3": "#9a7cf0", "warn": "#ff6050",
   "focus": "#96b0cc", "groups": [["Start here", 1], ["Reference", 6]]}
accent is links, the current section and the section numbers; accent2 the callouts; the title's gradient runs
accent, accent3, accent2. groups are the sidebar's headings, each with the section number it starts at."""
import argparse
import html
import json
import re
from pathlib import Path

THEME = {"bg": "#0b0b0e", "panel": "#131317", "raise": "#1b1b20", "rule": "#2a2a31", "ink": "#e9e4da",
         "muted": "#a29e96", "accent": "#f0a830", "accent2": "#3cc8b4", "accent3": "#9a7cf0", "warn": "#ff6050",
         "focus": "#96b0cc", "groups": []}


def rgba(hex_colour, alpha):
    h = hex_colour.lstrip("#")
    return f"rgba({int(h[0:2], 16)}, {int(h[2:4], 16)}, {int(h[4:6], 16)}, {alpha})"


def palette(t):
    return (f"--g-bg: {t['bg']}; --g-panel: {t['panel']}; --g-raise: {t['raise']}; --g-rule: {t['rule']}; "
            f"--g-ink: {t['ink']}; --g-muted: {t['muted']}; --g-accent: {t['accent']}; --g-accent2: {t['accent2']}; "
            f"--g-accent3: {t['accent3']}; --g-warn: {t['warn']}; --g-focus: {t['focus']}; "
            f"--g-accent-t: {rgba(t['accent'], .14)}; --g-accent-u: {rgba(t['accent'], .45)}; "
            f"--g-accent2-t: {rgba(t['accent2'], .08)}; --g-bar-bg: {rgba(t['bg'], .86)};")


PAGE_CSS = """
:root { %PALETTE%
  --paper: var(--g-bg); --sheet: var(--g-raise); --rule: var(--g-rule); --ink: var(--g-ink); --muted: var(--g-muted);
  --hot: var(--g-accent); --hot-t: var(--g-accent-t); --hot-ink: var(--g-accent);
  --cool: var(--g-accent2); --cool-t: var(--g-accent2-t);
  --bar: 56px; --side: 264px;
  color-scheme: dark;
}
body { font: 400 17px/1.65 "Barlow", "Helvetica Neue", Arial, sans-serif; padding: 0; }
h1, h2, h3, .site .home, .sidebar .group { font-family: "Barlow Semi Condensed", "Barlow", sans-serif; }
h1 { font-size: 2.6rem; letter-spacing: .04em; }
h2 { border-top: 1px solid var(--g-rule); padding-top: 1.6rem; margin-top: 3.2rem; font-size: 1.5rem; scroll-margin-top: calc(var(--bar) + 16px); }
h3 { scroll-margin-top: calc(var(--bar) + 16px); }
h2 .num { color: var(--g-accent); }
a { color: var(--g-accent); text-decoration-color: var(--g-accent-u); text-decoration-thickness: 1px; }
a:hover { background: none; text-decoration-color: var(--g-accent); }
strong { color: #fff; }
code { background: var(--g-raise); color: var(--g-ink); border: 1px solid var(--g-rule); }
pre { background: var(--g-panel); border: 1px solid var(--g-rule); }
th { color: var(--g-muted); border-bottom: 1px solid var(--g-rule); }
td { border-bottom-color: var(--g-rule); }
tbody tr:hover td { background: var(--g-panel); }
li::marker { color: var(--g-accent); }
.callout { border-left-color: var(--g-accent2); background: var(--cool-t); }
.status, details { background: var(--g-panel); border: 1px solid var(--g-rule); }
figure.shot img { box-shadow: 0 0 0 1px var(--g-rule), 0 8px 28px rgba(0, 0, 0, .5); border-radius: 6px; }
figcaption { color: var(--g-muted); }
.skip { background: var(--g-accent); color: var(--g-bg); }

/* the top bar, across the page and in view */
.page { min-height: 100vh; }
.page > .site { position: sticky; top: 0; z-index: 10; max-width: none; height: var(--bar); margin: 0; padding: 0 24px;
                display: flex; align-items: center; gap: 1rem; border-bottom: 1px solid var(--g-rule);
                background: var(--g-bar-bg); backdrop-filter: blur(10px); -webkit-backdrop-filter: blur(10px); }
.site .home { color: var(--g-ink); font-size: 1.3rem; letter-spacing: .12em; }
.site .home::before { content: ""; display: inline-block; width: .55em; height: .55em; margin-right: .5em; border-radius: 50%;
                      background: var(--g-accent); box-shadow: 0 0 10px var(--g-accent); vertical-align: .06em; }
.site .home:hover { color: var(--g-accent); }
.site nav { gap: .2rem 1.4rem; font-size: .95rem; }
.site nav a { color: var(--g-muted); text-decoration: none; }
.site nav a:hover { color: var(--g-ink); }
.site nav a[aria-current] { color: var(--g-accent); }
main { padding: 40px 24px 80px; }
"""

HOME_CSS = """
main { max-width: 52rem; padding-top: 72px; }
main > h1 { display: inline-block; font-size: clamp(3rem, 9vw, 5rem); line-height: 1; margin-bottom: 1.2rem; letter-spacing: .08em;
            background: linear-gradient(90deg, var(--g-accent), var(--g-accent3) 55%, var(--g-accent2)); color: transparent;
            -webkit-background-clip: text; background-clip: text; }
.lede { font-size: 1.2rem; color: var(--g-ink); max-width: 60ch; }
main > ul { list-style: none; padding: 0; display: grid; grid-template-columns: repeat(auto-fit, minmax(15rem, 1fr));
            gap: 14px; margin: 2rem 0; }
main > ul li { max-width: none; margin: 0; padding: 16px 18px; background: var(--g-panel); border: 1px solid var(--g-rule);
               border-radius: 10px; font-size: .97rem; }
main > ul li:hover { border-color: var(--g-accent); }
main > ul li > a:first-child { font-weight: 600; }
"""

MANUAL_CSS = """
.layout { display: grid; grid-template-columns: var(--side) minmax(0, 1fr); }
.sidebar { position: sticky; top: var(--bar); height: calc(100vh - var(--bar)); overflow-y: auto; padding: 28px 20px 40px 24px;
           border-right: 1px solid var(--g-rule); background: var(--g-bg); scrollbar-width: thin; }
.sidebar .group { margin: 1.4rem 0 .4rem; font-size: .8rem; font-weight: 700; letter-spacing: .1em; text-transform: uppercase;
                  color: var(--g-ink); }
.sidebar .group:first-child { margin-top: 0; }
.sidebar ol { list-style: none; padding: 0; margin: 0; }
.sidebar li { margin: 0; max-width: none; }
.sidebar a { display: flex; gap: .6em; padding: 4px 10px; margin-left: -10px; border-radius: 6px; color: var(--g-muted);
             text-decoration: none; font-size: .93rem; line-height: 1.45; }
.sidebar a .n { min-width: 1.4em; color: #5c5c64; font-variant-numeric: tabular-nums; text-align: right; }
.sidebar a:hover { color: var(--g-ink); }
.sidebar a[aria-current] { color: var(--g-accent); background: var(--g-accent-t); }
.sidebar a[aria-current] .n { color: var(--g-accent); }
main { max-width: 50rem; margin: 0; padding-left: 56px; }
nav.contents { display: none; }
main > h2:first-of-type { margin-top: 2rem; }
.menu { display: none; }
@media (max-width: 960px) {
  .layout { display: block; }
  .menu { display: inline-flex; align-items: center; gap: .5em; font: inherit; font-size: .95rem; color: var(--g-ink);
          background: var(--g-raise); border: 1px solid var(--g-rule); border-radius: 6px; padding: 5px 12px; cursor: pointer; }
  .page > .site .menu { order: -1; }
  .sidebar { position: fixed; z-index: 9; top: var(--bar); left: 0; width: min(var(--side), 85vw); transform: translateX(-100%);
             transition: transform .2s; box-shadow: 0 0 40px rgba(0, 0, 0, .6); visibility: hidden; }
  body.nav-open .sidebar { transform: none; visibility: visible; }
  main { padding-left: 24px; }
}
@media (max-width: 600px) { .site nav { display: none; } }
"""

INSTALL_CSS = """
:root[data-theme="dark"] { %PALETTE%
  --bg: var(--g-bg); --fg: var(--g-ink); --dim: var(--g-muted); --accent: var(--g-accent); --on-accent: var(--g-bg);
  --bad: var(--g-warn); --focus: var(--g-focus);
}
"""

EMU_CSS = """
:root[data-theme="dark"] { %PALETTE%
  --ground: var(--g-bg); --ink: var(--g-ink); --muted: var(--g-muted); --rule: var(--g-rule); --accent: var(--g-accent);
  --teal: var(--g-accent2); --card: var(--g-panel); --bad: var(--g-warn); --focus: var(--g-focus);
  --bg: var(--g-bg); --fg: var(--g-ink); --dim: var(--g-muted); --line: var(--g-rule); --on: var(--g-accent2); --err: var(--g-warn);
}
"""

# the manual's sidebar: the section it shows is the last one whose heading is above the top bar's edge; Contents opens
# and closes it on a narrow screen
MANUAL_JS = """
(function () {
  var links = Array.prototype.slice.call(document.querySelectorAll('.sidebar a'));
  var heads = links.map(function (a) { return document.getElementById(a.hash.slice(1)); });
  var menu = document.querySelector('.menu');
  var shown = null;
  function show() {
    var edge = 90, at = 0;
    for (var i = 0; i < heads.length; i++) if (heads[i] && heads[i].getBoundingClientRect().top <= edge) at = i;
    if (window.innerHeight + window.scrollY >= document.body.scrollHeight - 2) at = heads.length - 1;
    if (links[at] === shown) return;
    if (shown) shown.removeAttribute('aria-current');
    shown = links[at];
    shown.setAttribute('aria-current', 'location');
    var side = shown.closest('.sidebar'), r = shown.getBoundingClientRect(), s = side.getBoundingClientRect();
    if (r.top < s.top + 40 || r.bottom > s.bottom - 40) side.scrollTop += r.top - s.top - s.height / 3;
  }
  var queued = false;
  window.addEventListener('scroll', function () {
    if (!queued) { queued = true; requestAnimationFrame(function () { queued = false; show(); }); }
  }, { passive: true });
  function open(on) { document.body.classList.toggle('nav-open', on); menu.setAttribute('aria-expanded', on); }
  menu.addEventListener('click', function () { open(!document.body.classList.contains('nav-open')); });
  links.forEach(function (a) { a.addEventListener('click', function () { open(false); }); });
  document.addEventListener('keydown', function (e) { if (e.key === 'Escape') open(false); });
  show();
})();
"""


def once(text, old, new, page):
    if text.count(old) != 1:
        raise SystemExit(f"site_theme: {page}: expected {old!r} once (has make_site.py's page changed?)")
    return text.replace(old, new)


def dark(text, page):
    text = re.sub(r'<html([^>]*?)\s+data-theme="[a-z]+"', r"<html\1", text)
    return once(text, '<html lang="en"', '<html lang="en" data-theme="dark"', page)


def style(text, css, page, fonts=None):
    link = f'<link rel="stylesheet" href="{fonts}">\n' if fonts else ""
    return once(text, "</head>", f"{link}<style>{css}</style>\n</head>", page)


def sidebar(text, page, groups):
    sections = re.findall(r'<h2 id="s(\d+)"><span class="num">\d+</span>(.*?)</h2>', text)
    if not sections:
        raise SystemExit(f"site_theme: {page}: no numbered sections (## N. Title) for the sidebar")
    starts = {int(n): g for g, n in groups}
    out, open_list = [], False
    for num, title in sections:
        if int(num) in starts:
            if open_list:
                out.append("</ol>")
            out.append(f'<p class="group">{html.escape(starts[int(num)])}</p><ol>')
            open_list = True
        elif not open_list:
            out.append("<ol>")
            open_list = True
        out.append(f'<li><a href="#s{num}"><span class="n">{num}</span><span>{title}</span></a></li>')
    out.append("</ol>")
    aside = '<aside class="sidebar" id="sidebar"><nav aria-label="Manual">' + "".join(out) + "</nav></aside>\n"
    menu = ('<button class="menu" type="button" aria-controls="sidebar" aria-expanded="false">'
            '<span aria-hidden="true">&#9776;</span> Contents</button>')
    text = once(text, '<header class="site">', '<header class="site">' + menu, page)
    text = once(text, '<main id="content"', '<div class="layout">\n' + aside + '<main id="content"', page)
    text = once(text, "</main>", "</main>\n</div>", page)
    return once(text, "</body>", f"<script>{MANUAL_JS}</script>\n</body>", page)


def main():
    ap = argparse.ArgumentParser(description="Theme fm1-base's site output.")
    ap.add_argument("site", type=Path)
    ap.add_argument("name", help="fm1.toml's name in lower case")
    ap.add_argument("--theme", type=Path, help="a JSON theme file (keys as in this script's docstring)")
    a = ap.parse_args()
    theme = dict(THEME)
    if a.theme and a.theme.exists():
        theme.update(json.loads(a.theme.read_text(encoding="utf-8")))
    pal = palette(theme)
    site = a.site

    pkgs = sorted((site / "firmware").glob(f"{a.name}-*.fwsc"))
    if len(pkgs) != 1:
        raise SystemExit(f"site_theme: expected one {a.name}-*.fwsc in {site / 'firmware'}, found {len(pkgs)}")
    pkg = pkgs[0].name
    version = pkg[len(a.name) + 1:-len(".fwsc")]

    p = site / "index.html"
    t = p.read_text(encoding="utf-8")
    p.write_text(style(dark(t, p), (PAGE_CSS + HOME_CSS).replace("%PALETTE%", pal), p, "fonts/fonts.css"),
                 encoding="utf-8")

    p = site / "manual" / "index.html"
    if p.exists():
        t = p.read_text(encoding="utf-8").replace("{{VERSION}}", version).replace("{{PKG}}", pkg)
        t = style(dark(t, p), (PAGE_CSS + MANUAL_CSS).replace("%PALETTE%", pal), p, "../fonts/fonts.css")
        p.write_text(sidebar(t, p, theme["groups"]), encoding="utf-8")

    for p, css in ((site / "install" / "index.html", INSTALL_CSS), (site / "emu" / "index.html", EMU_CSS),
                   (site / "emu" / "live.html", EMU_CSS)):
        if p.exists():
            t = p.read_text(encoding="utf-8")
            p.write_text(style(dark(t, p), css.replace("%PALETTE%", pal), p), encoding="utf-8")
    print(f"site_theme: {site}: dark, the manual's sidebar ({version}, {pkg})")


if __name__ == "__main__":
    main()
