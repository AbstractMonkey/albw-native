#!/usr/bin/env python3
"""Generate native/platform/menu_font.h: proportional Inter Medium MTSDF atlas.

Uses msdf-atlas-gen (v1.4+) to bake a 512x256 RGBA8 multi-channel + true-SDF
("mtsdf") atlas at 27 px em size with 4 px distance range and 2 px outer padding,
extracts tabular digit centering and OpenType GPOS kerning pairs via Pillow
(libraqm), and packs the RGBA buffer in planar LZ4-block format (no -lz dep).

Usage:
  python3 tools/gen_menu_font.py [font_path] [--fallback-sdf] [--preview /path.png]
  python3 tools/gen_menu_font.py --arabic [font_path] [--preview /path.png]

--arabic generates native/platform/menu_font_ar.h instead: the Arabic letters' presentation forms (isolated,
final, initial, medial, lam-alef) for the Name Entry overlay, from Noto Kufi Arabic (SIL Open Font License 1.1;
Debian / Ubuntu: fonts-noto-core). The forms are the font's own contextual glyphs, chosen by its GSUB through
Pillow's raqm layout (a zero-width joiner on the joining side), which msdf-atlas-gen's charset cannot select:
the atlas is a single-channel SDF (the --fallback-sdf renderer), 512x512, stored as one LZ4-block plane.
"""

import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFont

FONT_CANDIDATES = [
    "/usr/share/fonts/opentype/inter/Inter-Medium.otf",
    "/usr/share/fonts/truetype/inter/Inter-Medium.ttf",
    "/usr/share/fonts/inter/Inter-Medium.otf",
]

CHARSET_SPEC = (
    "[0x20, 0x7E], 0xB0, 0xB7, [0xC0, 0xC2], 0xC4, [0xC7, 0xCF], "
    "[0xD1, 0xD4], 0xD6, 0xD7, [0xD9, 0xDC], 0xDF, [0xE0, 0xFC], 0xFF, "
    "0x0152, 0x0153, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, "
    "0x2022, 0x2026, 0x2039, 0x203A, [0x2190, 0x2193], 0x25B6, 0x25C0, "
    "0x25C6, 0x2713"
)

ATLAS_W = 512
ATLAS_H = 256
EM_SIZE = 27
PX_RANGE = 4
OUTER_PADDING = 2
MIN_KERN = 0.015


def expand_charset():
    cps = []
    cps.extend(range(0x20, 0x7F))
    cps.extend([0xB0, 0xB7])
    cps.extend(range(0xC0, 0xC3))
    cps.append(0xC4)
    cps.extend(range(0xC7, 0xD0))
    cps.extend(range(0xD1, 0xD5))
    cps.extend([0xD6, 0xD7])
    cps.extend(range(0xD9, 0xDD))
    cps.append(0xDF)
    cps.extend(range(0xE0, 0xFD))
    cps.extend([
        0xFF, 0x0152, 0x0153, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D,
        0x2022, 0x2026, 0x2039, 0x203A, 0x2190, 0x2191, 0x2192, 0x2193,
        0x25B6, 0x25C0, 0x25C6, 0x2713,
    ])
    return sorted(set(cps))


def lz4_compress_block(src: bytes) -> bytes:
    """Compress raw bytes as a single standard LZ4 block (greedy hash-chain)."""
    n = len(src)
    out = bytearray()
    anchor = 0
    pos = 0
    head = {}
    max_dist = 65535
    mf_limit = n - 12

    def write_len(length: int):
        while length >= 255:
            out.append(255)
            length -= 255
        out.append(length)

    if n < 13:
        lit_len = n
        out.append((min(lit_len, 15) << 4))
        if lit_len >= 15:
            write_len(lit_len - 15)
        out.extend(src)
        return bytes(out)

    while pos < mf_limit:
        h = src[pos : pos + 4]
        ref = head.get(h, -1)
        head[h] = pos
        if ref >= 0 and (pos - ref) <= max_dist and src[ref : ref + 4] == h:
            # Extend backward while matching literals remain
            while pos > anchor and ref > 0 and src[pos - 1] == src[ref - 1]:
                pos -= 1
                ref -= 1

            lit_len = pos - anchor
            match_end = pos + 4
            ref_end = ref + 4
            last_match_limit = n - 5
            while match_end < last_match_limit and src[match_end] == src[ref_end]:
                match_end += 1
                ref_end += 1
            match_len = match_end - pos
            ml_token = match_len - 4

            token = (min(lit_len, 15) << 4) | min(ml_token, 15)
            out.append(token)
            if lit_len >= 15:
                write_len(lit_len - 15)
            out.extend(src[anchor:pos])

            offset = pos - ref
            out.extend(struct.pack("<H", offset))
            if ml_token >= 15:
                write_len(ml_token - 15)

            # Populate hash entries slightly inside skipped match for better ratio
            fill_end = min(match_end - 3, mf_limit)
            for k in range(pos + 1, fill_end, 2):
                head[src[k : k + 4]] = k

            pos = match_end
            anchor = pos
        else:
            pos += 1

    # Trailing literals (standard LZ4 end-of-block sequence has no offset/match)
    lit_len = n - anchor
    out.append(min(lit_len, 15) << 4)
    if lit_len >= 15:
        write_len(lit_len - 15)
    out.extend(src[anchor:n])
    return bytes(out)


def lz4_decompress_block(src: bytes, dst_len: int) -> bytes:
    """Exact reference decoder matching ui_layout.c ui_font_decompress_rgba()."""
    out = bytearray(dst_len)
    sp = 0
    dp = 0
    slen = len(src)

    while sp < slen:
        tok = src[sp]
        sp += 1
        lit_len = tok >> 4
        if lit_len == 15:
            while True:
                b = src[sp]
                sp += 1
                lit_len += b
                if b != 255:
                    break
        out[dp : dp + lit_len] = src[sp : sp + lit_len]
        sp += lit_len
        dp += lit_len
        if dp >= dst_len:
            break

        off = src[sp] | (src[sp + 1] << 8)
        sp += 2
        if off == 0 or off > dp:
            raise ValueError(f"invalid lz4 offset {off} at dp={dp}")
        ml = (tok & 0x0F) + 4
        if (tok & 0x0F) == 15:
            while True:
                b = src[sp]
                sp += 1
                ml += b
                if b != 255:
                    break
        for _ in range(ml):
            out[dp] = out[dp - off]
            dp += 1

    if dp != dst_len:
        raise ValueError(f"decompressed {dp} != expected {dst_len}")
    return bytes(out)


def run_msdf_atlas_gen(font_path: str, cps: list[int], tmpdir: str):
    bin_path = shutil.which("msdf-atlas-gen") or "/opt/msdf-atlas-gen/build/bin/msdf-atlas-gen"
    if not os.path.exists(bin_path):
        raise FileNotFoundError(
            "msdf-atlas-gen not found; pass --fallback-sdf for pure-Python EDT fallback"
        )
    cs_path = os.path.join(tmpdir, "charset.txt")
    png_path = os.path.join(tmpdir, "atlas.png")
    json_path = os.path.join(tmpdir, "atlas.json")
    with open(cs_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(CHARSET_SPEC + "\n")

    cmd = [
        bin_path,
        "-font", font_path,
        "-charset", cs_path,
        "-type", "mtsdf",
        "-format", "png",
        "-yorigin", "top",
        "-size", str(EM_SIZE),
        "-pxrange", str(PX_RANGE),
        "-pxpadding", str(OUTER_PADDING),
        "-dimensions", str(ATLAS_W), str(ATLAS_H),
        "-imageout", png_path,
        "-json", json_path,
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"msdf-atlas-gen failed ({proc.returncode}):\n{proc.stderr}")

    meta = json.load(open(json_path, encoding="utf-8"))
    img = Image.open(png_path).convert("RGBA")
    if img.size != (ATLAS_W, ATLAS_H):
        raise RuntimeError(f"unexpected atlas size {img.size} != {(ATLAS_W, ATLAS_H)}")

    by_cp = {g["unicode"]: g for g in meta["glyphs"]}
    missing = [cp for cp in cps if cp not in by_cp]
    if missing:
        raise RuntimeError(f"missing glyphs from atlas: {missing}")

    # Verify the outer texel border inside each glyph's padded atlasBounds has zero alpha bleed
    import numpy as np
    arr = np.array(img, dtype=np.uint8)
    med = np.median(arr[:, :, :3], axis=2)
    for g in meta["glyphs"]:
        ab = g.get("atlasBounds")
        if not ab:
            continue
        ax0 = int(round(ab["left"] - 0.5))
        ay0 = int(round(ab["top"] - 0.5))
        ax1 = int(round(ab["right"] - 0.5))
        ay1 = int(round(ab["bottom"] - 0.5))
        ring_a = max(
            int(arr[ay0, ax0 : ax1 + 1, 3].max()),
            int(arr[ay1, ax0 : ax1 + 1, 3].max()),
            int(arr[ay0 : ay1 + 1, ax0, 3].max()),
            int(arr[ay0 : ay1 + 1, ax1, 3].max()),
        )
        ring_m = max(
            float(med[ay0, ax0 : ax1 + 1].max()),
            float(med[ay1, ax0 : ax1 + 1].max()),
            float(med[ay0 : ay1 + 1, ax0].max()),
            float(med[ay0 : ay1 + 1, ax1].max()),
        )
        if ring_a > 0 or ring_m > 16.0:
            raise RuntimeError(
                f"gutter bleed detected for U+{g['unicode']:04X}: "
                f"maxA={ring_a} maxMed={ring_m}"
            )

    return img, meta


def run_fallback_sdf(font_path: str, cps: list[int], items=None, atlas_w=ATLAS_W, atlas_h=ATLAS_H,
                     layout_engine=None):
    """Pure-Python Pillow + NumPy signed distance fallback (R=G=B=A single-channel SDF).

    items: (key code point, text to render) pairs; default: each code point rendered on its own."""
    import numpy as np

    if items is None:
        items = [(cp, chr(cp)) for cp in cps]
    if layout_engine is None:
        pil_font = ImageFont.truetype(font_path, EM_SIZE * 4)
    else:
        pil_font = ImageFont.truetype(font_path, EM_SIZE * 4, layout_engine=layout_engine)
    ATLAS_W, ATLAS_H = atlas_w, atlas_h  # noqa: N806 (this atlas' size)
    img = Image.new("RGBA", (ATLAS_W, ATLAS_H), (0, 0, 0, 0))
    arr = np.zeros((ATLAS_H, ATLAS_W, 4), dtype=np.uint8)

    def edt_1d(f):
        n = len(f)
        v = np.zeros(n, dtype=np.int32)
        z = np.zeros(n + 1, dtype=np.float32)
        k = 0
        v[0] = 0
        z[0] = -1e20
        z[1] = 1e20
        for q in range(1, n):
            while True:
                r = v[k]
                s = ((f[q] + q * q) - (f[r] + r * r)) / (2.0 * (q - r))
                if s > z[k]:
                    break
                k -= 1
            k += 1
            v[k] = q
            z[k] = s
            z[k + 1] = 1e20
        d = np.zeros(n, dtype=np.float32)
        k = 0
        for q in range(n):
            while z[k + 1] < q:
                k += 1
            dx = q - v[k]
            d[q] = dx * dx + f[v[k]]
        return d

    def dist2d(mask):
        h, w = mask.shape
        inf = 1e12
        g = np.where(mask, 0.0, inf).astype(np.float32)
        for y in range(h):
            g[y] = edt_1d(g[y])
        for x in range(w):
            g[:, x] = edt_1d(g[:, x])
        return np.sqrt(g)

    cur_x, cur_y, row_h = OUTER_PADDING, OUTER_PADDING, 0
    glyphs = []
    asc, desc = pil_font.getmetrics()
    scale = 1.0 / (EM_SIZE * 4.0)

    for cp, ch in items:
        adv = pil_font.getlength(ch) * scale
        bbox = pil_font.getbbox(ch, anchor="ls")
        if not bbox or bbox[2] <= bbox[0] or bbox[3] <= bbox[1]:
            glyphs.append({"unicode": cp, "advance": adv})
            continue
        pad_hr = PX_RANGE * 4
        bw = (bbox[2] - bbox[0]) + pad_hr * 2
        bh = (bbox[3] - bbox[1]) + pad_hr * 2
        tmp = Image.new("L", (bw, bh), 0)
        dr = ImageDraw.Draw(tmp)
        dr.text((pad_hr - bbox[0], pad_hr - bbox[1]), ch, font=pil_font, fill=255, anchor="ls")
        alpha = np.array(tmp) >= 128
        sd_hi = dist2d(~alpha) - dist2d(alpha)
        # Convert signed distance (pixels at 4x resolution) to [0..255]: interior > 0.5, exterior < 0.5
        sd_atlas = (0.5 + sd_hi / (PX_RANGE * 4.0)).clip(0.0, 1.0)
        if alpha.any() and (~alpha).any():
            assert sd_atlas[alpha].mean() > 0.5 > sd_atlas[~alpha].mean()
        sd_img = Image.fromarray((sd_atlas * 255.0 + 0.5).astype(np.uint8))
        aw = max(1, (bw + 3) // 4)
        ah = max(1, (bh + 3) // 4)
        sd_small = np.array(sd_img.resize((aw, ah), Image.Resampling.BILINEAR), dtype=np.uint8)
        if cur_x + aw + OUTER_PADDING >= ATLAS_W:
            cur_x = OUTER_PADDING
            cur_y += row_h + OUTER_PADDING * 2
            row_h = 0
        if cur_y + ah + OUTER_PADDING >= ATLAS_H:
            raise RuntimeError(f"fallback atlas overflowed {ATLAS_W}x{ATLAS_H}")
        for c in range(4):
            arr[cur_y : cur_y + ah, cur_x : cur_x + aw, c] = sd_small
        glyphs.append({
            "unicode": cp,
            "advance": adv,
            "planeBounds": {
                "left": (bbox[0] - pad_hr) * scale,
                "top": (bbox[1] - pad_hr) * scale,
                "right": (bbox[2] + pad_hr) * scale,
                "bottom": (bbox[3] + pad_hr) * scale,
            },
            "atlasBounds": {
                "left": cur_x,
                "top": cur_y,
                "right": cur_x + aw,
                "bottom": cur_y + ah,
            },
        })
        cur_x += aw + OUTER_PADDING * 2
        row_h = max(row_h, ah)

    img = Image.fromarray(arr)  # (h, w, 4) uint8: RGBA
    meta = {
        "metrics": {
            "ascender": -asc * scale,
            "descender": desc * scale,
            "lineHeight": (asc + desc) * scale * 1.2,
        },
        "glyphs": glyphs,
    }
    return img, meta


def extract_kerning(font_path: str, cps: list[int]) -> list[tuple[int, int, float]]:
    """Extract GPOS kerning pairs without contextual ligatures (calt/liga/dlig)."""
    f = ImageFont.truetype(font_path, 2048)
    features = ["-calt", "-liga", "-dlig", "kern"]
    # Keep digits completely unkerned so tabular numeric alignment never shifts.
    digit_set = set(range(ord("0"), ord("9") + 1))
    valid_cps = [cp for cp in cps if cp > 0x20 and cp not in digit_set]
    singles = {cp: f.getlength(chr(cp), features=features) for cp in valid_cps}

    pairs = []
    for a in valid_cps:
        la = singles[a]
        ca = chr(a)
        for b in valid_cps:
            k = (f.getlength(ca + chr(b), features=features) - la - singles[b]) / 2048.0
            if abs(k) >= MIN_KERN:
                pairs.append((a, b, k))

    # Keep sorted by encoded uint32 key ((a << 16) | b) for binary search in C
    pairs.sort(key=lambda t: (t[0] << 16) | t[1])
    return pairs


def pick_font_path(argv_font: str | None) -> str:
    if argv_font:
        if not os.path.exists(argv_font):
            raise FileNotFoundError(f"font not found: {argv_font}")
        return argv_font
    for p in FONT_CANDIDATES:
        if os.path.exists(p):
            return p
    raise FileNotFoundError(f"Inter Medium font not found in {FONT_CANDIDATES}")


ARABIC_FONT_CANDIDATES = [
    "/usr/share/fonts/truetype/noto/NotoKufiArabic-Regular.ttf",
    "/usr/share/fonts/noto/NotoKufiArabic-Regular.ttf",
    "/usr/share/fonts/google-noto/NotoKufiArabic-Regular.ttf",
]
# The letters Name Entry accepts (platform/menu.c ne_is_arabic): hamza .. ghain, faa .. yaa
ARABIC_LETTERS = set(range(0x0621, 0x063B)) | set(range(0x0641, 0x064B))
AR_ATLAS_W = 512
AR_ATLAS_H = 512


def arabic_items() -> list[tuple[int, str]]:
    """(presentation form, text that makes the font draw it) for every Arabic presentation form (FE80..FEFC, FBE8, FBE9) whose
    letters Name Entry accepts: the form's letter(s) with a zero-width joiner on each joining side."""
    import unicodedata

    zwj = "\u200d"
    context = {"<isolated>": "{}", "<final>": zwj + "{}", "<initial>": "{}" + zwj, "<medial>": zwj + "{}" + zwj}
    items = []
    # alef maksura's Presentation Forms-A initial and medial forms are drawn too, though rtl_core.h no longer uses them
    for cp in [0xFBE8, 0xFBE9, *range(0xFE80, 0xFEFD)]:
        d = unicodedata.decomposition(chr(cp)).split()
        if len(d) < 2 or d[0] not in context:
            continue
        base = "".join(chr(int(h, 16)) for h in d[1:])
        if all(ord(b) in ARABIC_LETTERS for b in base):
            items.append((cp, context[d[0]].format(base)))
    return items


def main_arabic(font_arg: str | None, preview_path: str | None):
    from PIL import features

    if not features.check("raqm"):
        raise RuntimeError("Pillow without raqm (libraqm / HarfBuzz / FriBiDi): it cannot choose the contextual forms")
    font_path = font_arg
    if not font_path:
        font_path = next((p for p in ARABIC_FONT_CANDIDATES if os.path.exists(p)), None)
    if not font_path or not os.path.exists(font_path):
        raise FileNotFoundError(f"Noto Kufi Arabic not found in {ARABIC_FONT_CANDIDATES}")
    items = arabic_items()
    img, meta = run_fallback_sdf(font_path, [], items=items, atlas_w=AR_ATLAS_W, atlas_h=AR_ATLAS_H,
                                 layout_engine=ImageFont.Layout.RAQM)
    if preview_path:
        img.save(preview_path)

    # every form must be a real, distinct glyph: a missing GSUB form would repeat the isolated letter
    shapes = {}
    for g in meta["glyphs"]:
        if "atlasBounds" not in g:
            raise RuntimeError(f"U+{g['unicode']:04X} has no outline")
    pil = ImageFont.truetype(font_path, 128, layout_engine=ImageFont.Layout.RAQM)
    for cp, text in items:
        box = pil.getbbox(text, anchor="ls")
        ink = Image.new("L", (box[2] - box[0], box[3] - box[1]), 0)
        ImageDraw.Draw(ink).text((-box[0], -box[1]), text, font=pil, fill=255, anchor="ls")
        key = (ink.size, ink.tobytes())
        if key in shapes:
            raise RuntimeError(f"U+{cp:04X} draws like U+{shapes[key]:04X}: the font has no separate form")
        shapes[key] = cp

    rows = []
    for g in sorted(meta["glyphs"], key=lambda g: g["unicode"]):
        pb, ab = g["planeBounds"], g["atlasBounds"]
        rows.append((g["unicode"], g["advance"], pb["left"], pb["top"], pb["right"], pb["bottom"],
                     ab["left"] / AR_ATLAS_W, ab["top"] / AR_ATLAS_H, ab["right"] / AR_ATLAS_W,
                     ab["bottom"] / AR_ATLAS_H))

    plane = img.tobytes("raw", "R")   # R = G = B = A in this atlas: one plane, copied to all four on upload
    compressed = lz4_compress_block(plane)
    if lz4_decompress_block(compressed, len(plane)) != plane:
        raise AssertionError("LZ4 round-trip verification failed")

    font_name = os.path.basename(font_path)
    lines = [
        f"/* Generated by tools/gen_menu_font.py --arabic from {font_name}: do not edit.",
        " * Font: Noto Kufi Arabic (SIL Open Font License 1.1, packaging/licenses/NotoKufiArabic-OFL.txt).",
        " * The Arabic letters' presentation forms for the Name Entry overlay, drawn as the font's own contextual",
        " * glyphs (its GSUB, through HarfBuzz). Keys: Arabic Presentation Forms-B code points (U+FE80..U+FEFC) and",
        " * alef maksura's initial and medial forms (U+FBE8, U+FBE9), unused: rtl_core.h gives alef maksura only its",
        " * isolated and final forms, as the game's fonts have no others.",
        f" * Atlas: {AR_ATLAS_W}x{AR_ATLAS_H} single-channel SDF ({EM_SIZE}px em, pxrange={PX_RANGE}, "
        f"padding={OUTER_PADDING}), R = G = B = A.",
        f" * Payload: one LZ4-block plane, {len(compressed)} B (raw {len(plane)} B).",
        " */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define MENU_FONT_AR_ATLAS_W      {AR_ATLAS_W}",
        f"#define MENU_FONT_AR_ATLAS_H      {AR_ATLAS_H}",
        f"#define MENU_FONT_AR_PX_RANGE     {PX_RANGE}.0f",
        f"#define MENU_FONT_AR_GLYPH_COUNT  {len(rows)}",
        f"#define MENU_FONT_AR_PLANE_BYTES  {len(plane)}",
        f"#define MENU_FONT_AR_LZ4_BYTES    {len(compressed)}",
        "",
        "#ifndef UI_FONT_TYPES_DEFINED",
        "#define UI_FONT_TYPES_DEFINED",
        "typedef struct {",
        "    uint32_t cp;",
        "    float adv;",
        "    float pl, pt, pr, pb;",
        "    float al, at, ar, ab;",
        "} UiGlyph;",
        "",
        "typedef struct {",
        "    uint32_t pair;",
        "    float kern;",
        "} UiKern;",
        "#endif",
        "",
        f"static const UiGlyph ui_font_ar_glyphs[{len(rows)}] = {{",
    ]
    for cp, adv, pl, pt, pr, pb_y, al, at, ar, ab_v in rows:
        lines.append(
            f"    {{ 0x{cp:04X}u, {adv:.6f}f, "
            f"{pl:.6f}f, {pt:.6f}f, {pr:.6f}f, {pb_y:.6f}f, "
            f"{al:.6f}f, {at:.6f}f, {ar:.6f}f, {ab_v:.6f}f }},"
        )
    lines.append("};")
    lines.append("")
    lines.append(f"static const unsigned char ui_font_ar_atlas_lz4[{len(compressed)}] = {{")
    for off in range(0, len(compressed), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in compressed[off : off + 16]) + ",")
    lines.append("};")
    lines.append("")

    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = os.path.join(repo_root, "native", "platform", "menu_font_ar.h")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"wrote {out_path}: {len(rows)} forms, {len(compressed)} B lz4 ({len(compressed)/1024:.1f} KiB)")


def main():
    args = sys.argv[1:]
    fallback = "--fallback-sdf" in args
    arabic = "--arabic" in args
    preview_path = None
    font_arg = None
    i = 0
    while i < len(args):
        if args[i] in ("--fallback-sdf", "--arabic"):
            i += 1
        elif args[i] == "--preview" and i + 1 < len(args):
            preview_path = args[i + 1]
            i += 2
        else:
            font_arg = args[i]
            i += 1

    if arabic:
        main_arabic(font_arg, preview_path)
        return
    font_path = pick_font_path(font_arg)
    cps = expand_charset()

    with tempfile.TemporaryDirectory() as tmpdir:
        if fallback:
            img, meta = run_fallback_sdf(font_path, cps)
        else:
            img, meta = run_msdf_atlas_gen(font_path, cps, tmpdir)

    if preview_path:
        img.save(preview_path)

    # Measure H cap-height cleanly via Pillow at 2048 upem
    pil_hi = ImageFont.truetype(font_path, 2048)
    h_box = pil_hi.getbbox("H", anchor="ls")
    cap_height = (-h_box[1] / 2048.0) if h_box else 0.727539

    by_cp = {g["unicode"]: g for g in meta["glyphs"]}
    digit_advs = [by_cp[ord(d)]["advance"] for d in "0123456789"]
    tab_adv = max(digit_advs)

    glyph_rows = []
    for cp in sorted(cps):
        g = by_cp[cp]
        adv = g["advance"]
        pb = g.get("planeBounds")
        ab = g.get("atlasBounds")
        if pb and ab:
            pl, pt, pr, pb_y = pb["left"], pb["top"], pb["right"], pb["bottom"]
            al = ab["left"] / ATLAS_W
            at = ab["top"] / ATLAS_H
            ar = ab["right"] / ATLAS_W
            ab_v = ab["bottom"] / ATLAS_H
        else:
            pl = pt = pr = pb_y = 0.0
            al = at = ar = ab_v = 0.0
        if ord("0") <= cp <= ord("9"):
            dx = 0.5 * (tab_adv - adv)
            pl += dx
            pr += dx
            adv = tab_adv
        glyph_rows.append((cp, adv, pl, pt, pr, pb_y, al, at, ar, ab_v))

    kerns = extract_kerning(font_path, cps)

    # Planar RGBA8: [all R][all G][all B][all A]
    raw_rgba = img.tobytes("raw", "RGBA")
    npx = ATLAS_W * ATLAS_H
    planar = bytearray(npx * 4)
    for c in range(4):
        planar[c * npx : (c + 1) * npx] = raw_rgba[c::4]
    planar_bytes = bytes(planar)
    compressed = lz4_compress_block(planar_bytes)

    # Exact decoder self-test before writing C header
    roundtrip = lz4_decompress_block(compressed, len(planar_bytes))
    if roundtrip != planar_bytes:
        raise AssertionError("LZ4 planar round-trip verification failed")

    metrics = meta["metrics"]
    lines = [
        f"/* Generated by tools/gen_menu_font.py from {os.path.basename(font_path)}: do not edit.",
        " * Font: Inter Medium (SIL Open Font License 1.1).",
        f" * Atlas: {ATLAS_W}x{ATLAS_H} RGBA8 {'SDF' if fallback else 'MTSDF'} "
        f"({EM_SIZE}px em, pxrange={PX_RANGE}, padding={OUTER_PADDING}).",
        f" * Payload: planar LZ4-block [R|G|B|A] {len(compressed)} B (raw {len(planar_bytes)} B).",
        " */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define MENU_FONT_ATLAS_W      {ATLAS_W}",
        f"#define MENU_FONT_ATLAS_H      {ATLAS_H}",
        f"#define MENU_FONT_SIZE         {EM_SIZE}.0f",
        f"#define MENU_FONT_PX_RANGE     {PX_RANGE}.0f",
        f"#define MENU_FONT_ASCENDER     {metrics['ascender']:.6f}f",
        f"#define MENU_FONT_DESCENDER    {metrics['descender']:.6f}f",
        f"#define MENU_FONT_CAP_HEIGHT   {cap_height:.6f}f",
        f"#define MENU_FONT_LINE_HEIGHT  {metrics['lineHeight']:.6f}f",
        f"#define MENU_FONT_TAB_ADV      {tab_adv:.6f}f",
        f"#define MENU_FONT_GLYPH_COUNT  {len(glyph_rows)}",
        f"#define MENU_FONT_KERN_COUNT   {len(kerns)}",
        f"#define MENU_FONT_RAW_BYTES    {len(planar_bytes)}",
        f"#define MENU_FONT_LZ4_BYTES    {len(compressed)}",
        "",
        "#ifndef UI_FONT_TYPES_DEFINED",
        "#define UI_FONT_TYPES_DEFINED",
        "typedef struct {",
        "    uint32_t cp;",
        "    float adv;",
        "    float pl, pt, pr, pb;",
        "    float al, at, ar, ab;",
        "} UiGlyph;",
        "",
        "typedef struct {",
        "    uint32_t pair;",
        "    float kern;",
        "} UiKern;",
        "#endif",
        "",
        f"static const UiGlyph ui_font_glyphs[{len(glyph_rows)}] = {{",
    ]
    for cp, adv, pl, pt, pr, pb_y, al, at, ar, ab_v in glyph_rows:
        lines.append(
            f"    {{ 0x{cp:04X}u, {adv:.6f}f, "
            f"{pl:.6f}f, {pt:.6f}f, {pr:.6f}f, {pb_y:.6f}f, "
            f"{al:.6f}f, {at:.6f}f, {ar:.6f}f, {ab_v:.6f}f }},"
        )
    lines.append("};")
    lines.append("")
    if kerns:
        lines.append(f"static const UiKern ui_font_kerns[{len(kerns)}] = {{")
        for a, b, k in kerns:
            lines.append(f"    {{ 0x{((a << 16) | b):08X}u, {k:.6f}f }},")
        lines.append("};")
    else:
        lines.append("static const UiKern ui_font_kerns[1] = {{ 0u, 0.0f }};")
    lines.append("")
    lines.append(f"static const unsigned char ui_font_atlas_lz4[{len(compressed)}] = {{")
    for off in range(0, len(compressed), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in compressed[off : off + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    lines.append("")

    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = os.path.join(repo_root, "native", "platform", "menu_font.h")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))

    print(
        f"wrote {out_path}: {len(glyph_rows)} glyphs, {len(kerns)} kerns, "
        f"{len(compressed)} B lz4 ({len(compressed)/1024:.1f} KiB)"
    )


if __name__ == "__main__":
    main()
