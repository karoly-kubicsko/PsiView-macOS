#!/usr/bin/env python3
"""Makes the font of the labels in PDF files and ray-traced pictures: the letters of Inter SemiBold that labels need, as a small
TrueType font in core/src/font_data.cpp.

    assets/font/make_font.py Inter-SemiBold.otf       (Ubuntu: apt install fonts-inter; pip install fonttools)

Inter by Rasmus Andersson is under the SIL Open Font License (third_party/inter/LICENSE.txt), which allows to take a part of it
and to embed it. Its curves are turned from cubic into quadratic ones, because PDF files with TrueType fonts are taken by every
publisher. Letter k of CHARACTERS is glyph k + 1, so that the program needs no table for that.
"""
import base64
import io
import sys
import textwrap
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "core/src/font_data.cpp"
CHARACTERS = "".join(chr(c) for c in range(0x20, 0x7F)) + "°±·×Å–′″−"


def main(source):
    font = TTFont(source)
    glyphs, cmap, em = font.getGlyphSet(), font.getBestCmap(), font["head"].unitsPerEm
    names = [".notdef"] + [cmap[ord(c)] for c in CHARACTERS]
    outlines, metrics = {}, {}
    for name in names:
        pen = TTGlyphPen(None)
        glyphs[name].draw(Cu2QuPen(pen, max_err=em / 2000, reverse_direction=True))
        outlines[name] = pen.glyph()
        metrics[name] = (glyphs[name].width, 0)
    builder = FontBuilder(em, isTTF=True)
    builder.setupGlyphOrder(names)
    builder.setupCharacterMap({ord(c): cmap[ord(c)] for c in CHARACTERS})
    builder.setupGlyf(outlines)
    builder.setupHorizontalMetrics({n: (w, outlines[n].xMin if outlines[n].numberOfContours else 0) for n, (w, _) in metrics.items()})
    builder.setupHorizontalHeader(ascent=font["hhea"].ascent, descent=font["hhea"].descent)
    for table in ("post", "name", "OS/2"):   # a PDF file does not want them
        if table in builder.font:
            del builder.font[table]
    builder.font["head"].created = builder.font["head"].modified = font["head"].modified
    builder.font.recalcTimestamp = False
    data = io.BytesIO()
    builder.save(data)
    data = data.getvalue()
    text = "\n".join(f'    "{line}"' for line in textwrap.wrap(base64.b64encode(data).decode(), 120))
    escaped = CHARACTERS.replace("\\", "\\\\").replace('"', '\\"')
    OUTPUT.write_text(f"""\
// The letters of labels: a part of Inter SemiBold, copyright 2016 The Inter Project Authors (https://github.com/rsms/inter), under
// the SIL Open Font License 1.1 (third_party/inter/LICENSE.txt). Written by assets/font/make_font.py: do not edit.
#include "psiview/font.h"

namespace psiview {{

const char* const kFontCharacters = "{escaped}";

// A TrueType font of {len(data)} bytes, base64
const char* const kFontData =
{text};

}}  // namespace psiview
""", encoding="utf-8")
    print(f"{OUTPUT.relative_to(ROOT)}: {len(names)} glyphs, {len(data)} bytes")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
