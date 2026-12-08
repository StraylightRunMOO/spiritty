from pathlib import Path
import argparse
import hashlib
import tempfile
import os

p = argparse.ArgumentParser()
p.add_argument('directory', type=Path)
p.add_argument('output', type=Path)
p.add_argument('--regular-only', action='store_true')
p.add_argument('--face', action='append', type=Path)
p.add_argument('--validate-custom', action='store_true')
p.add_argument('--lite', action='store_true')
a = p.parse_args()
styles = ['Regular'] if a.regular_only else ['Regular', 'Bold', 'Italic', 'BoldItalic']
faces = a.face or [a.directory / ('ObelMono-' + s + '.ttf') for s in styles]
if len(faces) != len(styles): p.error('incorrect number of faces')
if a.validate_custom:
    from font_assets import validate
    for report in validate(faces, lite=a.lite):
        print(f"Embedded {report['family']}: {report['bytes']} bytes, coverage {report['coverage']}")
a.output.parent.mkdir(parents=True, exist_ok=True)
fd, tmp = tempfile.mkstemp(dir=a.output.parent)
try:
    with os.fdopen(fd, 'w') as f:
        f.write('/* Generated from trusted build-selected font assets. See installed license notice. */\n')
        for i, path in enumerate(faces):
            data = path.read_bytes()
            f.write(f'/* SHA256 {hashlib.sha256(data).hexdigest()} */\n')
            f.write(f'static const unsigned char esc_font_data_{i}[] = {{\n')
            for k in range(0,len(data),32): f.write(','.join(map(str,data[k:k+32]))+',\n')
            f.write('};\n')
    os.replace(tmp, a.output)
finally:
    if os.path.exists(tmp): os.unlink(tmp)
