"""Builds the HTML mockups of the Unreal front end (package A5).

Run ``python ue/mockups/build.py`` from the repository root. It writes one
self-contained HTML file per screen next to this script (no external resources, the
styles are repeated in every file so each can be opened or sent on its own) and
``index.html`` linking them. ``python ue/mockups/build.py --png`` also renders a PNG of
every screen with a headless Chrome or Edge, if one is found.

The screens mirror what pooltool has today (``pooltool/ani/hud.py``,
``pooltool/ani/menu/``, ``pooltool/config/__init__.py``, the shot viewer of
``pt.show``). Design rules: flat typography (13 px throughout, one bold weight), no
meaning carried by red against green alone (blue, orange and violet, plus a symbol
and a word), English labels.
"""

from __future__ import annotations

import html
import json
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

STAGE_W, STAGE_H = 1120, 700  # pooltool's window is 1400 x 875, aspect ratio 1.6

CSS = """
:root{
  --bg:#0f1319; --panel:#171d26; --panel2:#1e2632; --line:#2f3a4b;
  --text:#dfe6ee; --dim:#8d9bb0;
  --blue:#4ea1ff; --orange:#ffa23a; --violet:#b48cff; --yellow:#f2d65b;
  --cloth:#1d5f8c; --cloth2:#17506f; --wood:#5a3a22;
}
*{box-sizing:border-box}
html,body{margin:0;background:var(--bg);color:var(--text);
  font:13px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
a{color:var(--blue)}
b,strong,.h{font-weight:600}
.page{max-width:1180px;margin:0 auto;padding:16px}
.bar{display:flex;gap:12px;flex-wrap:wrap;align-items:center;margin-bottom:12px}
.bar .nav a{margin-right:12px}
.note{color:var(--dim)}
.note b{color:var(--text)}
.tools{display:flex;gap:16px;flex-wrap:wrap;margin:0 0 10px;padding:8px 10px;
  background:var(--panel);border:1px solid var(--line);border-radius:6px}
.tools label{display:flex;gap:6px;align-items:center;cursor:pointer}
.scroll{overflow-x:auto}
.stage{position:relative;width:__W__px;height:__H__px;margin:0 auto;overflow:hidden;
  border:1px solid var(--line);border-radius:6px;
  background:radial-gradient(ellipse at 50% 40%,#26303d 0%,#141a22 70%)}
.stage svg.scene{position:absolute;inset:0;width:100%;height:100%}
.abs{position:absolute}
.tag{display:inline-block;padding:0 6px;border:1px solid currentColor;border-radius:3px;
  font-size:12px}
.blue{color:var(--blue)} .orange{color:var(--orange)} .violet{color:var(--violet)}
.dim{color:var(--dim)}
.panel{background:rgba(23,29,38,.86);border:1px solid var(--line);border-radius:6px;
  padding:8px 10px}
.btn{display:block;width:100%;text-align:left;padding:8px 12px;margin:0 0 8px;
  background:var(--panel2);color:var(--text);border:1px solid var(--line);
  border-radius:5px;font:inherit;cursor:pointer}
.btn:hover,.btn:focus,.btn.sel{border-color:var(--blue);outline:none;
  box-shadow:inset 3px 0 0 var(--blue)}
.btn small{display:block;color:var(--dim)}
kbd{font:12px ui-monospace,Consolas,monospace;padding:0 5px;border:1px solid var(--line);
  border-bottom-width:2px;border-radius:3px;background:var(--panel2)}
select,input[type=number]{font:inherit;color:var(--text);background:var(--panel2);
  border:1px solid var(--line);border-radius:4px;padding:3px 6px}
table.rows{border-collapse:collapse;width:100%}
table.rows td{padding:6px 8px;border-top:1px solid var(--line);vertical-align:top}
table.rows tr:first-child td{border-top:0}
.chk{display:inline-block;width:16px;height:16px;border:1px solid var(--dim);
  border-radius:3px;vertical-align:-3px;text-align:center;line-height:14px;
  font-size:12px}
.chk.on{border-color:var(--blue);color:var(--blue)}
.chk.on::before{content:"\\2713"}
.state{font-size:12px}
@media (prefers-reduced-motion:no-preference){
  .glow{animation:glow 1s ease-in-out infinite alternate}
  @keyframes glow{from{opacity:.7}to{opacity:1}}
}
""".replace("__W__", str(STAGE_W)).replace("__H__", str(STAGE_H))

SCREENS = [
    ("hud.html", "In-game HUD", "english, jack, power, stats, help, log, ball in hand"),
    ("main_menu.html", "Main menu", "new game, settings, quit"),
    ("game_setup.html", "Game setup", "game type, table, gameplay options, start"),
    ("settings.html", "Settings", "graphics settings and their Unreal mapping"),
    ("viewer.html", "Viewer", "shot list, next and previous, parallel mode, title"),
]


def page(title: str, intro: str, body: str, script: str = "", current: str = "") -> str:
    links = " ".join(
        f'<a href="{f}">{html.escape(t)}</a>'
        if f != current
        else f"<b>{html.escape(t)}</b>"
        for f, t, _ in SCREENS
    )
    return f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>{html.escape(title)}</title>
<style>{CSS}</style>
</head>
<body>
<div class="page">
<div class="bar nav"><a href="index.html">All screens</a> {links}</div>
<p class="note">{intro}</p>
{body}
</div>
{f"<script>{script}</script>" if script else ""}
</body>
</html>
"""


# ---------------------------------------------------------------- the table backdrop

BALL_COLORS = {
    0: "#f4f1e8",
    1: "#f2d65b",
    2: "#3d6fd1",
    3: "#d9824a",
    4: "#7a4fc4",
    5: "#e8892b",
    6: "#3a9aa8",
    7: "#8c3b2a",
    8: "#1b1b1f",
    9: "#f2d65b",
}


def ball(x: float, y: float, n: int, r: float = 13, opacity: float = 1.0) -> str:
    color = BALL_COLORS[n]
    stripe = (
        f'<clipPath id="cp{n}"><circle cx="{x}" cy="{y}" r="{r}"/></clipPath>'
        f'<rect x="{x - r}" y="{y - r * 0.42}" width="{2 * r}" height="{r * 0.84}" '
        f'fill="{color}" clip-path="url(#cp{n})"/>'
        if n == 9
        else ""
    )
    base = "#f4f1e8" if n == 9 else color
    label = (
        f'<text x="{x}" y="{y + 4}" text-anchor="middle" font-size="11" '
        f'fill="{"#111" if n not in (8, 2, 4) else "#fff"}">{n}</text>'
        if n
        else ""
    )
    return (
        f'<g opacity="{opacity}"><circle cx="{x}" cy="{y}" r="{r}" fill="{base}" '
        f'stroke="#0006" stroke-width="1"/>{stripe}'
        f'<circle cx="{x}" cy="{y}" r="{r * 0.55}" fill="#fff" opacity="{0.9 if n else 0}"/>'
        f"{label}</g>"
    )


def pool_table(cx: float, cy: float, w: float, h: float, balls: str) -> str:
    """Top-down pool table (w x h of the cloth) drawn into the stage"""
    x0, y0 = cx - w / 2, cy - h / 2
    pockets = ""
    for px, py in [
        (x0, y0),
        (x0 + w, y0),
        (x0, y0 + h),
        (x0 + w, y0 + h),
        (x0, cy),
        (x0 + w, cy),
    ]:
        pockets += f'<circle cx="{px}" cy="{py}" r="19" fill="#05080c"/>'
    return f"""
<rect x="{x0 - 34}" y="{y0 - 34}" width="{w + 68}" height="{h + 68}" rx="14"
  fill="var(--wood)"/>
<rect x="{x0 - 14}" y="{y0 - 14}" width="{w + 28}" height="{h + 28}" rx="6"
  fill="#0c4766"/>
<rect x="{x0}" y="{y0}" width="{w}" height="{h}" fill="var(--cloth)"/>
{pockets}
<circle cx="{x0 + w * 0.75}" cy="{cy}" r="2" fill="#fff6"/>
<line x1="{x0 + w * 0.25}" y1="{y0}" x2="{x0 + w * 0.25}" y2="{y0 + h}"
  stroke="#fff3" stroke-width="1" stroke-dasharray="4 5"/>
{balls}"""


def hud_scene() -> str:
    cx, cy, w, h = 470, 372, 600, 300
    x0 = cx - w / 2
    rack = ""
    rx, ry = x0 + w * 0.72, cy
    order = [
        (0, 0, 1),
        (1, -1, 2),
        (1, 1, 3),
        (2, -2, 4),
        (2, 0, 9),
        (2, 2, 5),
        (3, -1, 6),
        (3, 1, 7),
        (4, 0, 8),
    ]
    for col, row, n in order:
        rack += ball(rx + col * 22.5, ry + row * 13, n)
    rack += ball(x0 + w * 0.25, cy + 40, 0)
    # aim line and cue
    aim = (
        f'<line x1="{x0 + w * 0.25}" y1="{cy + 40}" x2="{rx - 15}" y2="{ry + 6}" '
        'stroke="#fff" stroke-opacity=".5" stroke-dasharray="6 6"/>'
        f'<line x1="{x0 + w * 0.25 - 16}" y1="{cy + 44}" x2="{x0 + 20}" y2="{cy + 92}" '
        'stroke="#e8c58a" stroke-width="5" stroke-linecap="round"/>'
    )
    return (
        f'<svg class="scene" viewBox="0 0 {STAGE_W} {STAGE_H}" '
        'preserveAspectRatio="none" aria-hidden="true">'
        + pool_table(cx, cy, w, h, rack + aim)
        + "</svg>"
    )


# --------------------------------------------------------------------------- HUD page

HELP_ROWS = [
    ("Exit", [("Leave", "escape")]),
    (
        "Camera controls",
        [
            ("Rotate", "mouse"),
            ("Pan", "hold v + mouse"),
            ("Zoom", "hold left-click + mouse"),
        ],
    ),
    (
        "Aim controls",
        [
            ("Enter aim mode", "a"),
            ("Apply english", "hold e + mouse"),
            ("Elevate cue", "hold b + mouse"),
            ("Adjust power", "hold x + mouse"),
            ("Precise aiming", "hold f + mouse"),
            ("Raise head", "hold t + mouse"),
        ],
    ),
    (
        "Shot controls",
        [
            ("Stroke", "hold s (move mouse down then up)"),
            ("Take next shot", "a"),
            ("Undo shot", "z"),
            ("Replay shot", "r"),
            ("Pause shot", "space"),
            ("Rewind", "hold left-arrow (must be paused)"),
            ("Fast forward", "hold right-arrow (must be paused)"),
            ("Slow down", "down-arrow"),
            ("Speed up", "up-arrow"),
        ],
    ),
    (
        "Situational controls (not always active)",
        [
            (
                "Call shot",
                "hold c (mouse, click to confirm ball, mouse, click to confirm pocket)",
            ),
            (
                "Move ball",
                "hold g (mouse, click confirm ball, mouse, click to confirm move)",
            ),
            ("Cue different ball", "hold q (mouse, click to confirm)"),
        ],
    ),
]


def help_html() -> str:
    out = []
    for title, rows in HELP_ROWS:
        out.append(f'<div class="h" style="margin-top:8px">{html.escape(title)}</div>')
        for what, key in rows:
            out.append(
                f'<div>{html.escape(what)} <span class="dim">&ndash;</span> '
                f"<kbd>{html.escape(key)}</kbd></div>"
            )
    return "".join(out)


def english_widget() -> str:
    # ball face with the tip outline and the contact point; (a, b) in units of the radius
    return """
<svg width="110" height="110" viewBox="-55 -55 110 110" role="img"
  aria-label="Cue tip contact point at a = 0.250, b = 0.400 on the cue ball">
  <circle r="50" fill="#f4f1e8" stroke="#0007"/>
  <circle r="25" fill="none" stroke="#2b3a52" stroke-width="1.5" stroke-dasharray="3 3"
    cx="-12.5" cy="-20"/>
  <line x1="-50" y1="0" x2="50" y2="0" stroke="#0004"/>
  <line x1="0" y1="-50" x2="0" y2="50" stroke="#0004"/>
  <g stroke="#1d5fd0" stroke-width="2.5" fill="none">
    <circle cx="-12.5" cy="-20" r="6"/>
    <line x1="-22" y1="-20" x2="-3" y2="-20"/><line x1="-12.5" y1="-29" x2="-12.5" y2="-11"/>
  </g>
</svg>"""


def jack_widget() -> str:
    return """
<svg width="120" height="92" viewBox="0 0 120 92" role="img"
  aria-label="Cue elevation 18.00 degrees">
  <path d="M104 10 A 90 90 0 0 1 104 82" fill="none" stroke="#5b6b82" stroke-width="2"/>
  <g transform="rotate(18 104 46)">
    <rect x="6" y="43" width="98" height="6" rx="3" fill="#e8c58a"/>
    <rect x="6" y="43" width="8" height="6" rx="2" fill="#6b86a8"/>
  </g>
  <circle cx="104" cy="46" r="8" fill="#f4f1e8" stroke="#0007"/>
</svg>"""


def hud_page() -> str:
    log_lines = [
        ("good", "Player 2 pocketed the 9 ball. Player 2 wins the rack."),
        ("neutral", "Player 1 broke. Ball 3 pocketed."),
        ("bad", "Scratch: the cue ball was pocketed."),
        ("neutral", "Ball in hand for Player 2."),
        ("neutral", "Player 2 must hit the 1 ball first."),
    ]
    symbols = {
        "good": ("+", "blue", "ok"),
        "neutral": ("&bull;", "violet", "info"),
        "bad": ("!", "orange", "foul"),
    }
    log = "".join(
        f'<div class="{symbols[k][1]}"><b>{symbols[k][0]}</b> '
        f'<span class="dim">[{symbols[k][2]}]</span> {html.escape(t)}</div>'
        for k, t in reversed(log_lines)
    )
    stage = f"""
<div class="scroll"><div class="stage" id="stage">
{hud_scene()}

<div class="abs" id="hint" style="left:14px;top:12px">
  <span class="dim">Press <kbd>h</kbd> to toggle help</span></div>

<div class="abs" id="banner" style="left:50%;top:14px;transform:translateX(-50%);
  text-align:center">
  <span class="panel" id="bannerText">Aim mode. Press <kbd>s</kbd> and stroke to shoot.</span>
</div>

<div class="abs panel" id="help" style="left:14px;top:40px;width:430px;display:none;
  max-height:640px;overflow:auto">{help_html()}</div>

<div class="abs panel" id="stats" style="right:14px;top:12px;width:250px">
  <div class="h" style="display:flex;justify-content:space-between">
    <span class="blue">&#9654; Player 1</span><span class="blue">3</span></div>
  <div class="dim" style="display:flex;justify-content:space-between">
    <span>&nbsp;&nbsp;Player 2</span><span>5</span></div>
  <div class="dim" style="margin-top:6px;border-top:1px solid var(--line);padding-top:6px">
    Inning 4 &middot; Shot 11 &middot; 8 balls on table</div>
  <div style="margin-top:4px"><span class="tag blue">active</span>
    <span class="dim">marked by &#9654;, bold and blue</span></div>
</div>

<div class="abs panel glow orange" id="bih" style="right:14px;top:128px;width:250px">
  <b>&#9888; BALL IN HAND</b>
  <div class="dim">Anywhere on the table. Hold <kbd>g</kbd> to move the cue ball.</div>
</div>

<div class="abs panel" id="english" style="right:14px;top:206px;width:250px;
  display:flex;gap:10px;align-items:center">
  {english_widget()}
  <div><div class="h">English</div><div>(0.250, 0.400)</div>
    <div class="dim">a = side, b = height; tip outline dashed</div>
    <div class="dim">hold <kbd>e</kbd> + mouse</div></div>
</div>

<div class="abs panel" id="jack" style="right:14px;top:350px;width:250px;
  display:flex;gap:10px;align-items:center">
  {jack_widget()}
  <div><div class="h">Jack</div><div>18.00 deg</div>
    <div class="dim">cue elevation</div><div class="dim">hold <kbd>b</kbd> + mouse</div></div>
</div>

<div class="abs panel" id="power" style="right:14px;top:490px;width:250px">
  <div style="display:flex;justify-content:space-between"><b>Power</b>
    <span>2.50 m/s</span></div>
  <div style="position:relative;height:16px;margin:6px 0;background:#3a4558;
    border-radius:3px;overflow:hidden">
    <div style="width:36%;height:100%;background:linear-gradient(90deg,#4ea1ff,#b48cff)"></div>
    <div style="position:absolute;left:36%;top:0;bottom:0;width:2px;background:#fff"></div>
  </div>
  <div class="dim" style="display:flex;justify-content:space-between">
    <span>0.05</span><span>hold <kbd>x</kbd> + mouse</span><span>7.00</span></div>
</div>

<div class="abs panel" id="log" style="left:14px;bottom:12px;width:520px">{log}</div>

<div class="abs dim" style="right:14px;bottom:12px;text-align:right">
  pooltool<br>45 fps</div>
</div></div>"""
    tools = """
<div class="tools">
  <b>Show</b>
  <label><input type="checkbox" id="tHelp"> help overlay (h)</label>
  <label><input type="checkbox" id="tBih" checked> ball in hand</label>
  <label><input type="checkbox" id="tLog" checked> log window</label>
  <label><input type="checkbox" id="tOver"> game over</label>
</div>"""
    notes = """
<table class="rows" style="margin-top:12px">
<tr><td class="h">Active player</td><td>Today the active player is green. Here it is a
 <b>&#9654; marker</b>, bold type and blue; the others are plain and grey.</td></tr>
<tr><td class="h">Log window</td><td>Today good, neutral and bad messages are green, blue
 and red. Here each line has a symbol and a word as well: <span class="blue">+ [ok]</span>,
 <span class="violet">&bull; [info]</span>, <span class="orange">! [foul]</span>. Newest at
 the bottom; ten lines at most, the new one fades in over 0.6 s.</td></tr>
<tr><td class="h">Power bar</td><td>Today a red bar on grey. Here a blue-to-violet fill with a
 white marker and the number; 0.05 to 7 m/s.</td></tr>
<tr><td class="h">Ball in hand</td><td>Shown when the state's <code>ball_in_hand</code> is not
 <code>NONE</code>; the second line names the option (<code>ANYWHERE</code>,
 <code>BEHIND_LINE</code>, <code>SEMICIRCLE</code>) and glows slowly.</td></tr>
<tr><td class="h">Hidden elements</td><td>Each element can be hidden alone
 (<code>HUDElement</code>: help, logo, log, english, jack, power, stats, ball in hand);
 the Settings screen has one switch for all of them.</td></tr>
</table>"""
    script = """
const $=id=>document.getElementById(id);
function sync(){
  $('help').style.display=$('tHelp').checked?'block':'none';
  $('hint').style.display=$('tHelp').checked?'none':'block';
  $('bih').style.display=$('tBih').checked?'block':'none';
  $('log').style.display=$('tLog').checked?'block':'none';
  $('bannerText').innerHTML=$('tOver').checked
    ?'<b>Game over! Player 2 wins!</b> <span class="dim">Click to continue</span>'
    :'Aim mode. Press <kbd>s</kbd> and stroke to shoot.';
}
for(const id of ['tHelp','tBih','tLog','tOver'])$(id).addEventListener('change',sync);
document.addEventListener('keydown',e=>{if(e.key==='h'){$('tHelp').checked=!$('tHelp').checked;sync();}});
sync();
"""
    return page(
        "HUD mockup",
        "In-game HUD, mirroring <code>pooltool/ani/hud.py</code>. Toggle the parts below "
        "the bar; <kbd>h</kbd> works on this page too. The table is only a backdrop.",
        tools + stage + notes,
        script,
        "hud.html",
    )


# ------------------------------------------------------------------------ menus


def menu_frame(inner: str, aside: str = "") -> str:
    return f"""
<div class="scroll"><div class="stage" style="background:
  radial-gradient(ellipse at 50% 30%,#26303d 0%,#10151c 75%)">
<div class="abs dim" style="left:14px;top:12px">pooltool</div>
{inner}
{aside}
</div></div>"""


def main_menu_page() -> str:
    inner = """
<div class="abs" style="left:50%;top:150px;width:360px;transform:translateX(-50%)">
  <div class="h" style="font-size:15px;margin-bottom:14px;text-align:center">Main Menu</div>
  <button class="btn sel" data-d="Play some pool. Shortcut: n">New Game</button>
  <button class="btn" data-d="View and edit available settings.">Settings</button>
  <button class="btn" data-d="Closes pooltool. Shortcut: esc">Quit</button>
  <div class="dim" id="desc" style="margin-top:14px;min-height:20px;text-align:center">
    Play some pool. Shortcut: n</div>
</div>
<div class="abs dim" style="left:14px;bottom:12px">Keys: <kbd>n</kbd> new game,
  <kbd>esc</kbd> quit, <kbd>up</kbd>/<kbd>down</kbd> and <kbd>enter</kbd> choose.</div>"""
    script = """
const d=document.getElementById('desc');
for(const b of document.querySelectorAll('.btn')){
  const show=()=>{for(const o of document.querySelectorAll('.btn'))o.classList.remove('sel');
    b.classList.add('sel');d.textContent=b.dataset.d;};
  b.addEventListener('mouseenter',show);b.addEventListener('focus',show);
}"""
    return page(
        "Main menu mockup",
        "Mirrors <code>pooltool/ani/menu/menus/main_menu.py</code>: three buttons and a "
        "description line for the highlighted one. Hover or focus a button.",
        menu_frame(inner),
        script,
        "main_menu.html",
    )


GAME_TYPES = ["Eight Ball", "Nine Ball", "Three Cushion", "Snooker", "Sum to Three"]
TABLES = [
    "7 Ft Showood",
    "Generic Snooker",
    "Billiard (work in progress)",
    "Sum to Three (work in progress)",
]


def options(values: list[str], selected: str) -> str:
    return "".join(
        f"<option{' selected' if v == selected else ''}>{html.escape(v)}</option>"
        for v in values
    )


def checkbox_row(label: str, desc: str, on: bool, extra: str = "") -> str:
    return (
        f'<tr><td style="width:210px"><label><input type="checkbox"'
        f"{' checked' if on else ''}> {html.escape(label)}</label>{extra}</td>"
        f'<td class="dim">{html.escape(desc)}</td></tr>'
    )


HIDDEN_NOTE = (
    '<div class="state dim">hidden in the pooltool menu today; sent in new_game</div>'
)


def game_setup_page() -> str:
    rows = f"""
<tr><td style="width:210px">Game Type</td><td><select id="gt">{options(GAME_TYPES, "Nine Ball")}</select>
  <span class="dim">Choose the type of pool game to play.</span></td></tr>
<tr><td>Table</td><td><select id="tb">{options(TABLES, "7 Ft Showood")}</select>
  <span class="dim">Select the table you wish to play on.</span>
  <div class="dim" id="tbNote" style="margin-top:2px"></div></td></tr>
{checkbox_row("Enforce Rules", "Whether to enforce game rules or allow free play.", False)}
{checkbox_row("3D Physics", "Simulate balls in three dimensions: elevated strikes launch the ball, airborne balls bounce off the table, and cushion contacts respect the nose height.", False)}
{checkbox_row("Cue Collision", "If selected, the cue stick respects cushion and ball geometry, which constrains the cue's possible orientations. If unselected, the cue stick ignores all geometry.", True, HIDDEN_NOTE)}
"""
    inner = f"""
<div class="abs" style="left:14px;top:12px;margin-top:18px">
  <button class="btn" style="width:110px">&larr; Back</button></div>
<div class="abs" style="left:50%;top:70px;width:760px;transform:translateX(-50%)">
  <div class="h" style="font-size:15px;margin-bottom:12px">New Game</div>
  <div class="h dim" style="margin-bottom:6px">Play</div>
  <button class="btn sel" style="width:300px">Start Game
    <small>Enter the game with the currently selected settings</small></button>
  <div class="h dim" style="margin:16px 0 4px">Game Options</div>
  <div class="panel" style="padding:2px 6px"><table class="rows">{rows}</table></div>
  <div class="panel" style="margin-top:12px">
    <div class="h">Players</div>
    <div class="dim">Two players, <b>Player 1</b> and <b>Player 2</b>, as pooltool's default
    game; names can be edited before the start (new in the Unreal menu, sent as
    <code>players</code>).</div>
    <div style="margin-top:6px;display:flex;gap:10px;flex-wrap:wrap">
      <input value="Player 1" aria-label="Player 1 name" style="font:inherit;color:inherit;
        background:var(--panel2);border:1px solid var(--line);border-radius:4px;padding:3px 6px">
      <input value="Player 2" aria-label="Player 2 name" style="font:inherit;color:inherit;
        background:var(--panel2);border:1px solid var(--line);border-radius:4px;padding:3px 6px">
    </div>
  </div>
</div>"""
    script = """
const tb=document.getElementById('tb'),gt=document.getElementById('gt'),n=document.getElementById('tbNote');
const carom=['Three Cushion','Sum to Three'];
function sync(){
  const tc=carom.includes(gt.value);
  const t=tb.value;
  const isCaromTable=t.startsWith('Billiard')||t.startsWith('Sum to Three');
  n.textContent=(tc!==isCaromTable)?'This table does not fit the game type; the server answers with an error.':'';
}
tb.addEventListener('change',sync);gt.addEventListener('change',sync);sync();
"""
    return page(
        "Game setup mockup",
        "Mirrors <code>pooltool/ani/menu/menus/game_setup.py</code> and the gameplay "
        "settings (<code>pooltool/config/__init__.py</code>); the choices go into the "
        "<code>new_game</code> message. The player names are an addition.",
        menu_frame(inner),
        script,
        "game_setup.html",
    )


GRAPHICS = [
    (
        "Room",
        True,
        "Whether to render the room or not.",
        "Room geometry and lights visible or hidden.",
    ),
    (
        "Floor",
        True,
        "Whether to render the floor or not.",
        "Floor mesh visible or hidden.",
    ),
    (
        "Table",
        True,
        "Whether to render the table or not.",
        "Table model; off draws the bare playing surface, as pooltool does.",
    ),
    (
        "Environment Shadows",
        False,
        "Whether to render environmental shadows. Ball and cushion shadows are unaffected by this setting.",
        "Shadow quality of the room lights (off, or the engine's shadow setting).",
    ),
    (
        "Advanced Shader",
        True,
        "Whether to use the advanced shader. Uncheck for a cartoony visual effect.",
        "Material set: full materials, or flat unlit ones.",
    ),
    (
        "Lighting",
        True,
        "Whether to render scene lighting. When disabled, uses flat shading.",
        "Dynamic lights on, or unlit.",
    ),
    (
        "Physically-Based Rendering",
        False,
        "Use PBR materials for more realistic lighting and surface appearance.",
        "Always on in Unreal; this switch picks the high material quality level.",
    ),
    (
        "HUD Elements",
        True,
        "Show heads-up display elements like english indicator, power gauge, and stroke jack.",
        "Shows or hides all HUD widgets.",
    ),
]


def settings_page() -> str:
    rows = "".join(
        f'<tr><td style="width:230px"><label><input type="checkbox"'
        f"{' checked' if on else ''}> {html.escape(name)}</label></td>"
        f'<td class="dim">{html.escape(desc)}</td>'
        f'<td style="width:300px">{html.escape(unreal)}</td></tr>'
        for name, on, desc, unreal in GRAPHICS
    )
    rows += (
        '<tr><td><label>Frame Rate <input type="number" value="45" min="5" max="240" '
        'style="width:70px"></label></td>'
        '<td class="dim">Target frames per second when the application window is active. '
        "Values below 5 become 5.</td>"
        "<td>Frame rate limit (<code>t.MaxFPS</code>), 5 and up.</td></tr>"
    )
    inner = f"""
<div class="abs" style="left:14px;top:30px">
  <button class="btn" style="width:110px">&larr; Back</button></div>
<div class="abs" style="left:50%;top:70px;width:1020px;transform:translateX(-50%)">
  <div class="h" style="font-size:15px;margin-bottom:12px">Settings</div>
  <div class="h dim" style="margin-bottom:4px">Graphics</div>
  <div class="panel" style="padding:2px 6px"><table class="rows">
    <tr><td class="dim h">Setting</td><td class="dim h">What it does today</td>
      <td class="dim h">Suggested Unreal mapping</td></tr>
    {rows}</table></div>
  <p class="note">Not shown, as in pooltool today: <b>Maximum Lights</b> and
  <b>Inactive Frame Rate</b>. <b>Debug Visualizations</b> (collision shapes), which
  pooltool does show, is left out of this mockup. The gameplay options (game type,
  table, enforce rules, 3D physics, cue collision) are on the Game setup screen.</p>
  <p class="note">The window size is fixed (1400 x 875, aspect 1.6) in pooltool and is not
  a setting. Unreal runs windowed or full screen from the command line.</p>
</div>"""
    return page(
        "Settings mockup",
        "Mirrors <code>pooltool/ani/menu/menus/settings.py</code>: one section, "
        "<b>Graphics</b>, built from <code>GraphicsConfig</code>. The right column is a "
        "suggestion for the Unreal build, not pooltool behaviour.",
        menu_frame(inner),
        "",
        "settings.html",
    )


# ------------------------------------------------------------------------ viewer

SHOTS = [
    ("Break", 7.8, 14, ["#4ea1ff"]),
    ("Safety on the 1", 5.1, 9, ["#b48cff"]),
    ("Cut the 2 to the side", 4.2, 7, ["#ffa23a"]),
    ("Bank the 3", 6.4, 11, ["#f2d65b"]),
    ("Kick to the 4", 5.9, 10, ["#4ea1ff"]),
    ("Run out the 9", 3.7, 6, ["#b48cff"]),
]


def viewer_page() -> str:
    cx, cy, w, h = 580, 372, 520, 270
    x0, y0 = cx - w / 2, cy - h / 2
    paths = [
        f"M{x0 + 140} {cy + 40} L{x0 + 430} {cy - 10} L{x0 + 560} {y0 + 24}",
        f"M{x0 + 140} {cy + 40} L{x0 + 300} {y0 + 10} L{x0 + 520} {cy + 30}",
        f"M{x0 + 150} {cy + 60} L{x0 + 420} {cy + 120} L{x0 + 520} {y0 + 40}",
        f"M{x0 + 160} {cy + 20} L{x0 + 60} {y0 + 12} L{x0 + 400} {y0 + h - 10}",
        f"M{x0 + 120} {cy - 60} L{x0 + 330} {y0 + h - 8} L{x0 + 540} {cy - 50}",
        f"M{x0 + 200} {cy} L{x0 + 560} {cy + 70}",
    ]
    layers = ""
    for i, (p, shot) in enumerate(zip(paths, SHOTS)):
        layers += (
            f'<g class="shotpath" data-i="{i}"><path d="{p}" fill="none" '
            f'stroke="{shot[3][0]}" stroke-width="3" stroke-linejoin="round" '
            'stroke-dasharray="1 0"/>'
            f'<circle cx="{p.split()[0][1:]}" cy="{p.split()[1]}" r="9" '
            f'fill="none" stroke="{shot[3][0]}" stroke-width="2"/></g>'
        )
    balls = (
        ball(x0 + 140, cy + 40, 0)
        + ball(x0 + 300, cy - 12, 1)
        + ball(x0 + 430, cy - 10, 2)
    )
    scene = (
        f'<svg class="scene" viewBox="0 0 {STAGE_W} {STAGE_H}" preserveAspectRatio="none" '
        'aria-hidden="true">' + pool_table(cx, cy, w, h, layers + balls) + "</svg>"
    )
    items = "".join(
        f'<button class="btn" data-i="{i}"><b>{i + 1}.</b> {html.escape(name)}'
        f"<small>{dur:.1f} s &middot; {ev} events</small></button>"
        for i, (name, dur, ev, _) in enumerate(SHOTS)
    )
    stage = f"""
<div class="scroll"><div class="stage">
{scene}
<div class="abs" style="left:50%;top:12px;transform:translateX(-50%);text-align:center">
  <span class="panel" id="title">Practice session, Nine Ball</span>
  <div class="dim" id="sub" style="margin-top:4px"></div></div>
<div class="abs panel" style="left:14px;top:12px;width:230px;max-height:560px;overflow:auto">
  <div class="h" style="margin-bottom:6px">Shots <span class="dim">(6)</span></div>
  {items}
</div>
<div class="abs panel" style="right:14px;top:12px;width:230px">
  <div class="h">Controls</div>
  <div><kbd>n</kbd> next shot &middot; <kbd>p</kbd> previous shot</div>
  <div><kbd>enter</kbd> parallel mode on or off</div>
  <div><kbd>space</kbd> pause &middot; <kbd>r</kbd> restart</div>
  <div><kbd>&larr;</kbd> <kbd>&rarr;</kbd> rewind, fast forward (paused)</div>
  <div><kbd>&uarr;</kbd> <kbd>&darr;</kbd> speed up, slow down</div>
  <div><kbd>1</kbd> save camera &middot; <kbd>2</kbd> load camera</div>
  <div><kbd>esc</kbd> close the viewer</div>
</div>
<div class="abs panel" style="left:260px;right:14px;bottom:12px">
  <div style="display:flex;gap:8px;align-items:center;flex-wrap:wrap">
    <button class="btn" id="prev" style="width:auto;margin:0">&#9664; Previous</button>
    <button class="btn" id="pause" style="width:auto;margin:0">&#10074;&#10074; Pause</button>
    <button class="btn" id="next" style="width:auto;margin:0">Next &#9654;</button>
    <button class="btn" id="par" style="width:auto;margin:0">Parallel: off</button>
    <span class="dim">Speed</span><b id="spd">1x</b>
    <span style="flex:1"></span><span id="pos"></span>
  </div>
  <div style="position:relative;height:14px;margin-top:8px;background:#3a4558;
    border-radius:3px"><div id="bar" style="height:100%;width:30%;border-radius:3px;
    background:linear-gradient(90deg,#4ea1ff,#b48cff)"></div></div>
  <div class="dim" style="display:flex;justify-content:space-between">
    <span id="t0">0.0 s</span><span id="t1"></span></div>
</div>
<div class="abs dim" style="right:14px;bottom:110px;text-align:right" id="pmode"></div>
</div></div>"""
    notes = """
<table class="rows" style="margin-top:12px">
<tr><td class="h">Title</td><td>The <code>title</code> argument of <code>show()</code>, top
 centre. Without one pooltool shows <i>Press &lt;esc&gt; to continue program execution</i>.</td></tr>
<tr><td class="h">Parallel mode</td><td>All shots at once from the same starting layout, each
 path in its own colour; the colour is never the only cue, the list on the left carries
 the same number and a numbered ring marks each shot's start.</td></tr>
<tr><td class="h">One shot only</td><td>With a single shot the list, previous and next, and
 parallel mode are hidden; only the title and playback remain.</td></tr>
<tr><td class="h">Closing</td><td><kbd>esc</kbd> answers the server's <code>show</code> request
 with <code>ack</code>; the Python call returns.</td></tr>
</table>"""
    script = """
const SH=__SHOTS__;
let cur=0,par=false,paused=false,speed=1;
const $=id=>document.getElementById(id);
function render(){
  document.querySelectorAll('.btn[data-i]').forEach(b=>b.classList.toggle('sel',!par&&+b.dataset.i===cur));
  document.querySelectorAll('.shotpath').forEach(g=>{
    const on=par||+g.dataset.i===cur;g.style.display=on?'':'none';
    g.style.opacity=par?'.9':'1';
    g.firstChild.setAttribute('stroke-dasharray',par?(['1 0','8 4','2 4','10 3 2 3','6 6','1 0'][+g.dataset.i]):'1 0');
  });
  $('par').textContent='Parallel: '+(par?'on':'off');
  $('pause').innerHTML=paused?'&#9654; Play':'&#10074;&#10074; Pause';
  $('spd').textContent=speed+'x';
  $('pos').textContent=par?('All '+SH.length+' shots'):('Shot '+(cur+1)+' of '+SH.length);
  $('sub').textContent=par?'Parallel view':SH[cur][0];
  $('t1').textContent=(par?Math.max(...SH.map(s=>s[1])):SH[cur][1]).toFixed(1)+' s';
  $('pmode').textContent=par?'Shots shown: 1 to '+SH.length+' (dash patterns match the list)':'';
}
$('next').onclick=()=>{cur=(cur+1)%SH.length;render()};
$('prev').onclick=()=>{cur=(cur+SH.length-1)%SH.length;render()};
$('par').onclick=()=>{par=!par;render()};
$('pause').onclick=()=>{paused=!paused;render()};
document.querySelectorAll('.btn[data-i]').forEach(b=>b.onclick=()=>{cur=+b.dataset.i;par=false;render()});
document.addEventListener('keydown',e=>{
  if(e.key==='n')$('next').click();else if(e.key==='p')$('prev').click();
  else if(e.key==='Enter')$('par').click();else if(e.key===' '){e.preventDefault();$('pause').click();}
  else if(e.key==='ArrowUp'){speed=Math.min(8,speed*2);render();}
  else if(e.key==='ArrowDown'){speed=Math.max(0.125,speed/2);render();}
});
render();
""".replace("__SHOTS__", json.dumps([[s[0], s[1]] for s in SHOTS]))
    return page(
        "Viewer mockup",
        "The shot viewer of <code>pt.show()</code>: next and previous shot, parallel mode "
        "with all shots at once, and a title. The list and the bottom bar are new "
        "in the Unreal viewer; keys are the ones pooltool has. Click the buttons or press "
        "<kbd>n</kbd>, <kbd>p</kbd>, <kbd>enter</kbd>.",
        stage + notes,
        script,
        "viewer.html",
    )


# ------------------------------------------------------------------------ index


def index_page() -> str:
    cards = "".join(
        f'<li style="margin:6px 0"><a href="{f}"><b>{html.escape(t)}</b></a> '
        f'<span class="dim">&ndash; {html.escape(d)}</span></li>'
        for f, t, d in SCREENS
    )
    body = f"""
<div class="panel" style="max-width:720px">
<div class="h" style="margin-bottom:6px">Mockups of the Unreal front end</div>
<ul style="padding-left:18px;margin:0">{cards}</ul>
</div>
<p class="note" style="max-width:720px">Each file is self-contained and has no external
resources. They show what pooltool has today (<code>pooltool/ani/hud.py</code>,
<code>pooltool/ani/menu/</code>, <code>pooltool/config/</code>, <code>pt.show()</code>);
what is new is marked on the page. Colours: blue, orange and violet, always with a
symbol or a word; nothing relies on red against green.</p>
<p class="note">Rebuild with <code>python ue/mockups/build.py</code> (add <code>--png</code>
for the pictures).</p>"""
    return page(
        "Mockups index",
        "Start here: one page per screen.",
        body,
        "",
        "",
    )


def build_all() -> list[Path]:
    files = {
        "index.html": index_page(),
        "hud.html": hud_page(),
        "main_menu.html": main_menu_page(),
        "game_setup.html": game_setup_page(),
        "settings.html": settings_page(),
        "viewer.html": viewer_page(),
    }
    out = []
    for name, text in files.items():
        path = HERE / name
        path.write_text(text, encoding="utf-8", newline="\n")
        out.append(path)
    return out


def find_browser() -> str | None:
    for name in ("chrome", "msedge", "google-chrome", "chromium"):
        found = shutil.which(name)
        if found:
            return found
    for candidate in (
        r"C:\Program Files\Google\Chrome\Application\chrome.exe",
        r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    ):
        if Path(candidate).exists():
            return candidate
    return None


def render_pngs() -> list[Path]:
    browser = find_browser()
    if browser is None:
        print("no Chrome or Edge found; PNGs not written", file=sys.stderr)
        return []
    out = []
    for name, _, _ in SCREENS:
        html_path = HERE / name
        png = HERE / (html_path.stem + ".png")
        subprocess.run(
            [
                browser,
                "--headless=new",
                "--disable-gpu",
                "--hide-scrollbars",
                f"--window-size={STAGE_W + 40},{STAGE_H + 330}",
                f"--screenshot={png}",
                html_path.as_uri(),
            ],
            check=True,
            capture_output=True,
            timeout=120,
        )
        out.append(png)
    return out


if __name__ == "__main__":
    written = build_all()
    if "--png" in sys.argv:
        written += render_pngs()
    for path in written:
        print(path.relative_to(HERE.parent.parent))
