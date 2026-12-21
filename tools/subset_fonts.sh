#!/bin/bash
# Subset Roboto + Noto Sans JP/SC/KR to the characters the apps use. Needs: pip install fonttools
set -e
cd "$(dirname "$0")/.."
SRC=${FONT_SRC:?set FONT_SRC to a folder with the full Roboto and Noto Sans JP/SC/KR fonts}
python3 - <<'PY'
used = open('pc/common/used_chars.txt', encoding='utf-8').read()
latin = ''.join(chr(c) for c in list(range(0x20,0x7F))+list(range(0xA0,0x250))+list(range(0x400,0x460))+[0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x201E,0x2026,0x2022,0x00B7,0x00D7,0x203A,0x2039,0x20AC,0x2122,0x00B0,0x2192,0x2191])
open('/tmp/latin.txt','w',encoding='utf-8').write(''.join(sorted(set(latin+''.join(c for c in used if ord(c)<0x2E80)))))
open('/tmp/cjk.txt','w',encoding='utf-8').write(''.join(sorted(set(used)))+'0123456789°')
PY
for w in Regular Medium; do
  pyftsubset "$SRC/Roboto/static/Roboto-$w.ttf" --text-file=/tmp/latin.txt --output-file=fonts/Roboto-$w.ttf --layout-features='*' --name-IDs='*' --no-hinting 2>/dev/null
  for L in JP SC KR; do pyftsubset "$SRC/Noto_Sans_$L/static/NotoSans$L-$w.ttf" --text-file=/tmp/cjk.txt --output-file=fonts/NotoSans$L-$w.ttf --layout-features='*' --name-IDs='*' 2>/dev/null; done
done
ls -la fonts
