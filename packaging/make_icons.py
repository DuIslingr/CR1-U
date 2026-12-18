#!/usr/bin/env python3
"""The Windows .ico, macOS .icns and AppImage .png of the port's own icon (packaging/linux/<id>.svg - two rings,
not the game's art), with ImageMagick's `magick` for the pictures:

  packaging/make_icons.py <id> [<target> ...]
      -> packaging/windows/<id>.ico, packaging/macos/<id>.icns, packaging/linux/<id>.png,
         packaging/ios/Assets.xcassets (AppIcon), android/app/src/main/res (ic_launcher)
      targets: windows macos linux ios android (all by default)

Android's (8+) is adaptive - the launcher masks it to its own shape: the backdrop's colour behind the
rings drawn as a vector, scaled into the 66 dp of its 108 dp canvas no mask cuts, the same rings its
themed (monochrome) layer; Android 7 takes the SVG's own picture as PNGs per density.

iOS's is square and opaque - the system rounds its corners and shows transparency black - so the
SVG's rounded backdrop is drawn to the edges there, the picture flattened onto it.
"""
import json
import math
import re
import os
import struct
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))


def render(svg, size, out):
    subprocess.run(['magick', '-background', 'none', '-density', '384', svg, '-resize', f'{size}x{size}', out], check=True)


ADAPTIVE = '''<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@color/ic_launcher_background" />
    <foreground android:drawable="@drawable/ic_launcher_foreground" />
    <monochrome android:drawable="@drawable/ic_launcher_foreground" />
</adaptive-icon>
'''


def android(svg, res):
    """The launcher icon: res/mipmap-anydpi-v26/ic_launcher.xml (adaptive: a colour, the rings as a vector),
    res/mipmap-<density>/ic_launcher.png for Android 7"""
    with open(svg) as f:
        text = f.read()
    box = float(re.search(r'viewBox="0 0 ([0-9.]+) ', text).group(1))
    backdrop = re.search(r'<rect [^>]*fill="(#[0-9a-fA-F]+)"', text).group(1)
    rings = [dict(re.findall(r'([\w-]+)="([^"]*)"', c)) for c in re.findall(r'<circle [^>]*/>', text)]
    # (scaled about the canvas's centre, the farthest stroke edge 32 dp from it: inside the 66 dp safe zone)
    centre = box / 2
    reach = max(math.hypot(float(c['cx']) - centre, float(c['cy']) - centre) + float(c['r']) +
                float(c.get('stroke-width', 0)) / 2 for c in rings)
    scale = 32 / reach
    paths = []
    for c in rings:
        x, y, r = float(c['cx']), float(c['cy']), float(c['r'])
        paths.append('        <path android:pathData="M%g,%g a%g,%g 0 1,0 %g,0 a%g,%g 0 1,0 %g,0"\n'
                     '            android:strokeColor="%s" android:strokeWidth="%s" />\n'
                     % (x - r, y, r, r, 2 * r, r, r, -2 * r, c['stroke'], c.get('stroke-width', '1')))
    vector = ('<?xml version="1.0" encoding="utf-8"?>\n'
              '<!-- Made by packaging/make_icons.py from packaging/linux/*.svg: the port\'s own mark, not the game\'s art -->\n'
              '<vector xmlns:android="http://schemas.android.com/apk/res/android"\n'
              '    android:width="108dp" android:height="108dp" android:viewportWidth="108" android:viewportHeight="108">\n'
              '    <group android:translateX="%.4g" android:translateY="%.4g" android:scaleX="%.4g" android:scaleY="%.4g">\n'
              '%s    </group>\n</vector>\n' % (54 - centre * scale, 54 - centre * scale, scale, scale, ''.join(paths)))
    for folder, name, content in (('drawable', 'ic_launcher_foreground.xml', vector),
                                  ('values', 'ic_launcher.xml',
                                   '<?xml version="1.0" encoding="utf-8"?>\n<resources>\n'
                                   '    <color name="ic_launcher_background">%s</color>\n</resources>\n' % backdrop),
                                  ('mipmap-anydpi-v26', 'ic_launcher.xml', ADAPTIVE)):
        os.makedirs(os.path.join(res, folder), exist_ok=True)
        with open(os.path.join(res, folder, name), 'w') as f:
            f.write(content)
    for density, size in (('mdpi', 48), ('hdpi', 72), ('xhdpi', 96), ('xxhdpi', 144), ('xxxhdpi', 192)):
        os.makedirs(os.path.join(res, 'mipmap-' + density), exist_ok=True)
        render(svg, size, 'PNG32:' + os.path.join(res, 'mipmap-' + density, 'ic_launcher.png')) # (8-bit: aapt2's)


def main():
    ident = sys.argv[1]
    targets = set(sys.argv[2:]) or {'windows', 'macos', 'linux', 'ios', 'android'}
    unknown = targets - {'windows', 'macos', 'linux', 'ios', 'android'}
    if unknown:
        sys.exit('unknown target: ' + ' '.join(sorted(unknown)))
    svg = os.path.join(here, 'linux', ident + '.svg')
    if 'android' in targets:
        android(svg, os.path.join(here, '..', 'android', 'app', 'src', 'main', 'res'))
    if not targets & {'windows', 'macos', 'linux', 'ios'}:
        return
    if 'linux' in targets:
        render(svg, 256, os.path.join(here, 'linux', ident + '.png')) # (appimagetool wants a PNG at the AppDir's top)
    with tempfile.TemporaryDirectory() as tmp:
        if 'windows' in targets:
            os.makedirs(os.path.join(here, 'windows'), exist_ok=True)
            sizes = [16, 24, 32, 48, 64, 128, 256]
            pngs = []
            for s in sizes:
                p = os.path.join(tmp, f'{s}.png')
                render(svg, s, p)
                pngs.append(p)
            subprocess.run(['magick', *pngs, os.path.join(here, 'windows', ident + '.ico')], check=True)
        if 'macos' in targets:
            os.makedirs(os.path.join(here, 'macos'), exist_ok=True)
            # ICNS: 'icns', its length, then (type, length, PNG) chunks
            chunks = b''
            for kind, s in (('icp4', 16), ('icp5', 32), ('icp6', 64), ('ic07', 128), ('ic08', 256), ('ic09', 512),
                            ('ic10', 1024), ('ic11', 32), ('ic12', 64), ('ic13', 256), ('ic14', 512)):
                p = os.path.join(tmp, f'icns{s}.png')
                if not os.path.exists(p):
                    render(svg, s, p)
                with open(p, 'rb') as f:
                    data = f.read()
                chunks += kind.encode() + struct.pack('>I', 8 + len(data)) + data
            with open(os.path.join(here, 'macos', ident + '.icns'), 'wb') as f:
                f.write(b'icns' + struct.pack('>I', 8 + len(chunks)) + chunks)
        if 'ios' in targets:
            # iOS: one 1024 x 1024 icon (Xcode 14's single size) in an asset catalog, its backdrop square
            with open(svg) as f:
                square = re.sub(r'(<rect [^>]*?)\s+rx="[^"]*"', r'\1', f.read(), count=1)
            backdrop = re.search(r'<rect [^>]*fill="(#[0-9a-fA-F]+)"', square).group(1)
            flat_svg = os.path.join(tmp, 'ios.svg')
            with open(flat_svg, 'w') as f:
                f.write(square)
            icon_set = os.path.join(here, 'ios', 'Assets.xcassets', 'AppIcon.appiconset')
            os.makedirs(icon_set, exist_ok=True)
            subprocess.run(['magick', '-background', 'none', '-density', '1536', flat_svg, '-resize', '1024x1024',
                            '-background', backdrop, '-alpha', 'remove', '-alpha', 'off', os.path.join(icon_set, 'icon-1024.png')], check=True)
            info = {'author': 'xcode', 'version': 1}
            with open(os.path.join(here, 'ios', 'Assets.xcassets', 'Contents.json'), 'w') as f:
                json.dump({'info': info}, f, indent=2)
            with open(os.path.join(icon_set, 'Contents.json'), 'w') as f:
                json.dump({'images': [{'filename': 'icon-1024.png', 'idiom': 'universal', 'platform': 'ios', 'size': '1024x1024'}],
                           'info': info}, f, indent=2)


if __name__ == '__main__':
    main()
