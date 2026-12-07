#!/usr/bin/env python3
"""stage_dumps.py - 1.4.2: the raw dumps of art/stage* the preview reads
(SF_PREVIEW_STAGE=<dir>): "<w> <h>\\n" then the pixels; stage, rib, glow and
fx as brightness (1 byte), shapes as RGBA.

usage: python3 tools/stage_dumps.py <dir>
"""
import os
import sys

from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
for src, dst, mode in (('stage.jpg', 'stage.rgba', 'L'), ('stage_rib.jpg', 'rib.rgba', 'L'), ('stage_glow.jpg', 'glow.rgba', 'L'),
                       ('stage_fx.png', 'fx.rgba', 'L'), ('stage_shapes.png', 'shapes.rgba', 'RGBA')):
    im = Image.open(os.path.join(ROOT, 'art', src)).convert(mode)
    with open(os.path.join(out, dst), 'wb') as f:
        f.write(('%d %d\n' % im.size).encode())
        f.write(im.tobytes())
print('wrote', out)
