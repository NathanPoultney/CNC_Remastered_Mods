"""python workshop/make_art.py [site_svg]: write workshop/preview.svg and preview_map.svg (920x920, the Workshop previews of
the mod and the map) and, given a path, the 920x430 banner for the website. Our own artwork: no EA art or logos."""
import pathlib, sys

here = pathlib.Path(__file__).resolve().parent
FONT = "font-family=\"Rajdhani,'Arial Narrow',Impact,sans-serif\""
DEFS = '''<defs>
    <linearGradient id="sky" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#0c1218"/><stop offset=".55" stop-color="#3a2a20"/><stop offset="1" stop-color="#b4602a"/></linearGradient>
    <linearGradient id="t" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffe2a0"/><stop offset="1" stop-color="#d99a35"/></linearGradient>
    <radialGradient id="sun" cx="50%" cy="50%" r="50%"><stop offset="0" stop-color="#ffd48a" stop-opacity=".95"/><stop offset=".35" stop-color="#ff9a4a" stop-opacity=".5"/><stop offset="1" stop-color="#ff7a2a" stop-opacity="0"/></radialGradient>
    <pattern id="h" width="28" height="28" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><rect width="28" height="28" fill="#12100c"/><rect width="14" height="28" fill="#b98a24"/></pattern>
  </defs>'''

def scene():
    """A lone figure on a ridge against a low sun, the war on the horizon, inside a gunsight centred on (460, 178)."""
    return '''<circle cx="460" cy="190" r="260" fill="url(#sun)"/>
  <g fill="#2a1c16"><path d="M-200 300 L-60 262 60 280 190 240 300 274 430 250 560 276 690 236 820 272 960 248 1120 300 V420 H-200Z"/>
    <path d="M150 250v-44h10v-16h8v16h10v44zM742 246v-60h6v-22h5v22h7v60zM770 250v-30h34v30z"/></g>
  <g fill="none" stroke="#1c1310" stroke-width="5" stroke-linecap="round"><path d="M164 190Q150 150 176 120Q200 90 178 50"/><path d="M750 164Q772 130 748 96Q730 66 756 30"/></g>
  <g fill="#7dff5a" fill-opacity=".8"><path d="M96 318 l8-34 8 34zM112 322l6-22 6 22zM826 316l8-36 8 36zM808 322l6-22 6 22z"/></g>
  <path d="M-200 340 Q200 296 460 306 T1120 336 V480 H-200Z" fill="#0d0a09"/>
  <g fill="#0d0a09" stroke="#ffb45a" stroke-opacity=".55" stroke-width="1.5" stroke-linejoin="round">
    <path d="M448 226 L430 306 H446 L461 250 474 306 H491 L478 226Z"/>
    <path d="M440 150 Q461 140 484 150 L488 190 479 230 H447 L437 190Z"/>
    <path d="M446 118 Q446 100 462 100 Q479 100 479 118 L478 132 Q470 144 462 144 Q452 144 447 132Z"/>
    <path d="M440 114 Q444 96 462 95 Q482 96 485 112 L498 117 H440Z"/>
    <path d="M484 152 L500 182 522 176 524 186 496 198 478 172Z"/>
    <path d="M441 152 L426 186 452 206 500 194 498 184 456 191 444 182 456 160Z"/>
    <path d="M444 196 L556 164 558 171 502 188 500 206 491 208 488 193 446 206Z"/>
  </g>
  <g fill="none" stroke="#ffe2a0" stroke-width="3" stroke-opacity=".75"><circle cx="460" cy="178" r="150"/><circle cx="460" cy="178" r="84" stroke-opacity=".35" stroke-dasharray="4 10"/>
    <path d="M460 6V60M460 296V350M288 178H342M578 178H632"/></g>'''

def banner():
    return '''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 920 430" role="img" aria-label="Mercenary: Playground of Tiberium">
  %s
  <rect width="920" height="430" fill="url(#sky)"/>
  %s
  <rect y="322" width="920" height="90" fill="#0a0806" fill-opacity=".9"/>
  <text x="460" y="376" text-anchor="middle" %s font-size="58" font-weight="700" letter-spacing="14" fill="url(#t)" textLength="560" lengthAdjust="spacingAndGlyphs">MERCENARY</text>
  <text x="460" y="402" text-anchor="middle" %s font-size="22" letter-spacing="7" fill="#e8d3ae">PLAYGROUND OF TIBERIUM</text>
  <rect y="412" width="920" height="18" fill="url(#h)"/>
</svg>
''' % (DEFS, scene(), FONT, FONT)

def preview(subtitle):
    return '''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 920 920" width="920" height="920">
  %s
  <rect width="920" height="920" fill="url(#sky)"/>
  <g transform="translate(-460 60) scale(2)">
  %s
  </g>
  <rect y="650" width="920" height="240" fill="#0a0806" fill-opacity=".92"/>
  <text x="460" y="752" text-anchor="middle" %s font-size="92" font-weight="700" letter-spacing="10" fill="url(#t)" textLength="780" lengthAdjust="spacingAndGlyphs">MERCENARY</text>
  <text x="460" y="808" text-anchor="middle" %s font-size="40" letter-spacing="8" fill="#e8d3ae">PLAYGROUND OF TIBERIUM</text>
  <text x="460" y="862" text-anchor="middle" %s font-size="30" letter-spacing="8" fill="#b98a24">%s</text>
  <rect y="890" width="920" height="30" fill="url(#h)"/>
</svg>
''' % (DEFS, scene(), FONT, FONT, FONT, subtitle)

(here / 'preview.svg').write_text(preview('ACTION RPG'), encoding='utf-8')
(here / 'preview_map.svg').write_text(preview('THE MAP'), encoding='utf-8')
if len(sys.argv) > 1: pathlib.Path(sys.argv[1]).write_text(banner(), encoding='utf-8')
print('ok')
