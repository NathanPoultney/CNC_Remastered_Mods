"""python workshop/make_art.py [site_svg]: write workshop/preview.svg and preview_map.svg (920x920, the Workshop previews of the mod and the map) and, given a path,
the 920x430 banner for the website. Our own artwork: no EA art or logos."""
import pathlib, sys

here = pathlib.Path(__file__).resolve().parent

DEFS = '''<defs>
    <radialGradient id="g" cx="50%" cy="46%" r="70%"><stop offset="0" stop-color="#10401a"/><stop offset=".55" stop-color="#081d0d"/><stop offset="1" stop-color="#040a05"/></radialGradient>
    <radialGradient id="glow" cx="50%" cy="50%" r="50%"><stop offset="0" stop-color="#7dff5a" stop-opacity=".55"/><stop offset="1" stop-color="#7dff5a" stop-opacity="0"/></radialGradient>
    <linearGradient id="c1" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#d4ff9a"/><stop offset=".45" stop-color="#4fd13a"/><stop offset="1" stop-color="#0f5a18"/></linearGradient>
    <linearGradient id="c2" x1="1" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#a8f57a"/><stop offset=".5" stop-color="#2f9e2a"/><stop offset="1" stop-color="#0a3d10"/></linearGradient>
    <linearGradient id="t" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffe2a0"/><stop offset="1" stop-color="#d99a35"/></linearGradient>
    <pattern id="h" width="28" height="28" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><rect width="28" height="28" fill="#0b1409"/><rect width="14" height="28" fill="#b98a24"/></pattern>
  </defs>'''

def crystal(x, y, h, w, lean, fill):
    """A long diamond crystal rising from (x, y)."""
    tx, ty = x + lean, y - h
    return ('<path d="M%g %g L%g %g L%g %g L%g %g Z" fill="url(#%s)" stroke="#e6ffc8" stroke-opacity=".5" stroke-width="2"/>'
            '<path d="M%g %g L%g %g" stroke="#f4ffe0" stroke-opacity=".55" stroke-width="2"/>'
            % (x - w / 2, y, tx, ty, x + w / 2, y, x + lean / 3, y + w / 4, fill, x, y, tx, ty))

def scene():
    """Radar rings around a blossom of Tiberium crystals, centred on (460, 190)."""
    out = ['<g fill="none" stroke="#7dff5a" stroke-opacity=".28" stroke-width="2">',
           '<circle cx="460" cy="190" r="80"/><circle cx="460" cy="190" r="150"/><circle cx="460" cy="190" r="225"/><circle cx="460" cy="190" r="310"/>',
           '<path d="M460-120V480M120 190H800" stroke-opacity=".18"/></g>',
           '<ellipse cx="460" cy="230" rx="230" ry="120" fill="url(#glow)"/>']
    big = [(460, 270, 210, 46, 0, 'c1'), (420, 272, 160, 38, -60, 'c2'), (502, 272, 170, 38, 66, 'c2'),
           (388, 276, 100, 30, -95, 'c1'), (536, 276, 110, 30, 100, 'c1'), (440, 280, 120, 32, -20, 'c2'), (482, 280, 130, 32, 24, 'c1')]
    small = [(300, 300, 50, 18, -12, 'c2'), (330, 312, 34, 14, 10, 'c1'), (612, 304, 56, 18, 14, 'c2'), (640, 316, 30, 12, -8, 'c1'),
             (250, 318, 26, 12, 6, 'c1'), (690, 318, 28, 12, -6, 'c2'), (360, 318, 22, 10, -4, 'c1'), (570, 320, 24, 10, 6, 'c2')]
    out.append('<ellipse cx="460" cy="282" rx="190" ry="26" fill="#020602" fill-opacity=".8"/>')
    for c in small + big: out.append(crystal(*c))
    return '\n  '.join(out)

def banner():
    return '''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 920 430" role="img" aria-label="Tiberium Bloom">
  %s
  <rect width="920" height="430" fill="url(#g)"/>
  %s
  <rect y="412" width="920" height="18" fill="url(#h)"/>
  <rect y="322" width="920" height="90" fill="#040a05" fill-opacity=".85"/>
  <text x="460" y="384" text-anchor="middle" font-family="Rajdhani,'Arial Narrow',Impact,sans-serif" font-size="70" font-weight="700" letter-spacing="10" fill="url(#t)" textLength="760" lengthAdjust="spacingAndGlyphs">TIBERIUM BLOOM</text>
</svg>
''' % (DEFS, scene())

def preview(subtitle='SURVIVAL ROGUELIKE'):
    return '''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 920 920" width="920" height="920">
  %s
  <rect width="920" height="920" fill="url(#g)"/>
  <g transform="translate(-276 40) scale(1.6)">
  %s
  </g>
  <rect y="680" width="920" height="200" fill="#040a05" fill-opacity=".9"/>
  <text x="460" y="786" text-anchor="middle" font-family="Rajdhani,'Arial Narrow',Impact,sans-serif" font-size="84" font-weight="700" letter-spacing="10" fill="url(#t)" textLength="820" lengthAdjust="spacingAndGlyphs">TIBERIUM BLOOM</text>
  <text x="460" y="848" text-anchor="middle" font-family="Rajdhani,'Arial Narrow',Impact,sans-serif" font-size="40" letter-spacing="8" fill="#d8ecc0">%s</text>
  <rect y="890" width="920" height="30" fill="url(#h)"/>
</svg>
''' % (DEFS, scene(), subtitle)

(here / 'preview.svg').write_text(preview(), encoding='utf-8')
(here / 'preview_map.svg').write_text(preview('THE MAP'), encoding='utf-8')
if len(sys.argv) > 1: pathlib.Path(sys.argv[1]).write_text(banner(), encoding='utf-8')
print('ok')
