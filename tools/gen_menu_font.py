#!/usr/bin/env python3
"""Generate the menu's font headers in native/platform/. They are committed; builds and CI never run this.

  python3 tools/gen_menu_font.py [font]             menu_font.h: Inter Medium, a 512x272 four-channel atlas (MTSDF),
                                                    equal digit widths and the font's kerning
  python3 tools/gen_menu_font.py --chinese [font]   menu_font_zh.h: Noto Sans SC Medium, one-channel SDF, 1024 wide, as
                                                    high as needed. The characters: translations/menu/zh.po (when it is
                                                    there), the Chinese column of GLOSSARY.md, the language's own name
                                                    and the marks of STYLE-GUIDE.md, less what menu_font.h has
  python3 tools/gen_menu_font.py --arabic [font]    menu_font_ar.h: Noto Kufi Arabic, one-channel SDF, 512x512. The
                                                    letters' presentation forms (isolated, final, initial, medial,
                                                    lam-alef) are the font's own contextual glyphs, which msdf-atlas-gen's
                                                    charset cannot select: Pillow's raqm layout does (a zero-width joiner
                                                    on the joining side), and render_sdf draws them
  --preview FILE.png                                also saves the atlas as a picture

After a change to zh.po, only the second one: python3 tools/gen_menu_font.py --chinese NotoSansSC-Medium.otf

FONTS names the one file each header is made from; another file is refused, because another version of a font moves the
menu's text. Needs msdf-atlas-gen 1.4 (https://github.com/Chlumsky/msdf-atlas-gen), Pillow (with raqm) and NumPy. All
three fonts: SIL Open Font License 1.1 (packaging/licenses/). The atlases are packed as LZ4 blocks (no -lz dependency).
"""

import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SNAPSHOT = "https://snapshot.debian.org/archive/debian/"
FONTS = {   # header: the font, where it is from, the file, its SHA-256, where a system may have it
    "menu_font.h": (
        "Inter Medium 4.0", SNAPSHOT + "20231202T151523Z/pool/main/f/fonts-inter/fonts-inter_4.0%2Bds-1_all.deb",
        "Inter-Medium.otf", "1e65171fccd6f445b7742728454620ec2867356c849af78e71bf2c4f0e3d97ba",
        "/usr/share/fonts/opentype/inter/Inter-Medium.otf"),
    "menu_font_zh.h": (
        "Noto Sans SC Medium 2.004",
        "https://github.com/notofonts/noto-cjk/raw/Sans2.004/Sans/SubsetOTF/SC/NotoSansSC-Medium.otf",
        "NotoSansSC-Medium.otf", "7633f5a016d4dd95e685a69633d818aabc4644c4b08e26bd35b1b30c45ed5dda", None),
    "menu_font_ar.h": (
        "Noto Kufi Arabic Regular 2.102",
        SNAPSHOT + "20230819T093249Z/pool/main/f/fonts-noto/fonts-noto-core_20201225-2_all.deb",
        "NotoKufiArabic-Regular.ttf", "befb9d07506942ba2a7e0e85c65a24a76792c937d812bc80f1095d0f660cf330",
        "/usr/share/fonts/truetype/noto/NotoKufiArabic-Regular.ttf"),
}

ATLAS_W = 512
ATLAS_H = 272
EM_SIZE = 27
PX_RANGE = 4
OUTER_PADDING = 2
MIN_KERN = 0.015
ZH_ATLAS_W = 1024
ZH_ATLAS_MAX_H = 2048
ZH_EM_SIZE = 32


def expand_charset():
    """menu_font.h's characters: ASCII, the letters and marks of the European languages and Portuguese, a few signs"""
    cps = []
    cps.extend(range(0x20, 0x7F))
    cps.extend([0xA0, 0xA1, 0xAA, 0xAB, 0xB0, 0xB7, 0xBA, 0xBB, 0xBF])
    cps.extend(range(0xC0, 0xC5))
    cps.extend(range(0xC6, 0xD0))
    cps.extend(range(0xD1, 0xD8))
    cps.extend(range(0xD9, 0xDD))
    cps.append(0xDF)
    cps.extend(range(0xE0, 0xFD))
    cps.extend([
        0xFF, 0x0152, 0x0153, 0x0178, 0x1E9E, 0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E,
        0x2022, 0x2026, 0x2039, 0x203A, 0x20AC, 0x2190, 0x2191, 0x2192, 0x2193,
        0x25B6, 0x25C0, 0x25C6, 0x2713,
    ])
    return sorted(set(cps))


CHINESE_NAME = "简体中文"            # the language picker's entry
CHINESE_MARKS = "，。、：；！？（）"   # STYLE-GUIDE.md section 2; the quotation marks and the dash are in menu_font.h


def glossary_chinese(path: str) -> str:
    """the Chinese column of GLOSSARY.md's tables, without the marks that say how a word was checked"""
    out, col = [], None
    with open(path, encoding="utf-8") as f:
        for line in f:
            cells = [c.strip() for c in line.strip().strip("|").split("|")]
            if not line.startswith("|"):
                col = None
            elif "Chinese (Simpl.)" in cells:
                col = cells.index("Chinese (Simpl.)")
            elif col is not None and len(cells) > col:
                out.append(re.sub(r"`[^`]*`", "", cells[col]))
    if not out:
        raise RuntimeError(f"{path}: no table with a column 'Chinese (Simpl.)'")
    return "".join(out)


def chinese_charset() -> list[int]:
    import gen_menu_lang

    text = CHINESE_NAME + CHINESE_MARKS + glossary_chinese(os.path.join(ROOT, "translations", "menu", "GLOSSARY.md"))
    po = gen_menu_lang.chars(ROOT, "zh")
    print(f"zh.po: {len(po)} characters" if po else "no translations/menu/zh.po yet: the glossary's characters only")
    have = set(expand_charset())
    return sorted({ord(c) for c in text + po if ord(c) > 0x7E and ord(c) not in have})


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


def msdf_atlas_gen() -> tuple[str, str]:
    """the program and its version"""
    path = shutil.which("msdf-atlas-gen") or "/opt/msdf-atlas-gen/build/bin/msdf-atlas-gen"
    if not os.path.exists(path):
        raise SystemExit("msdf-atlas-gen not found: https://github.com/Chlumsky/msdf-atlas-gen")
    said = subprocess.run([path, "-version"], capture_output=True, text=True).stdout
    m = re.search(r"MSDF-Atlas-Gen v(\S+)\s+with MSDFgen v(\S+)", said)
    return path, f"msdf-atlas-gen {m.group(1)} (msdfgen {m.group(2)})" if m else "msdf-atlas-gen"


def run_msdf_atlas_gen(font_path: str, cps: list[int], kind: str, em: int, atlas_w: int, atlas_h: int):
    """-> (picture, layout), or None when the characters do not fit"""
    import numpy as np
    from PIL import Image

    with tempfile.TemporaryDirectory() as tmpdir:
        cs_path = os.path.join(tmpdir, "charset.txt")
        png_path = os.path.join(tmpdir, "atlas.png")
        json_path = os.path.join(tmpdir, "atlas.json")
        with open(cs_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(", ".join(f"0x{cp:X}" for cp in cps) + "\n")
        cmd = [
            msdf_atlas_gen()[0],
            "-font", font_path,
            "-charset", cs_path,
            "-type", kind,
            "-format", "png",
            "-yorigin", "top",
            "-size", str(em),
            "-pxrange", str(PX_RANGE),
            "-pxpadding", str(OUTER_PADDING),
            "-dimensions", str(atlas_w), str(atlas_h),
            "-imageout", png_path,
            "-json", json_path,
        ]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        said = proc.stdout + proc.stderr
        if "Could not fit" in said:
            return None
        if proc.returncode != 0 or not os.path.exists(json_path):
            raise RuntimeError(f"msdf-atlas-gen failed ({proc.returncode}):\n{said}")
        with open(json_path, encoding="utf-8") as f:
            meta = json.load(f)
        img = Image.open(png_path).convert("RGBA" if kind == "mtsdf" else "L")
        img.load()
    if img.size != (atlas_w, atlas_h):
        raise RuntimeError(f"unexpected atlas size {img.size} != {(atlas_w, atlas_h)}")
    missing = sorted(set(cps) - {g["unicode"] for g in meta["glyphs"]})
    if missing:
        raise RuntimeError("the font lacks " + " ".join(f"U+{cp:04X}" for cp in missing))

    # Nothing may bleed over the outer texel border inside a glyph's padded atlasBounds: zero true distance (alpha, or
    # the one channel), next to zero median
    arr = np.array(img, dtype=np.uint8)
    far = arr[:, :, 3] if kind == "mtsdf" else arr
    med = np.median(arr[:, :, :3], axis=2) if kind == "mtsdf" else arr
    for g in meta["glyphs"]:
        ab = g.get("atlasBounds")
        if not ab:
            continue
        x0, y0, x1, y1 = (int(round(ab[k] - 0.5)) for k in ("left", "top", "right", "bottom"))
        ring_a, ring_m = (max(float(p.max()) for p in (a[y0, x0:x1 + 1], a[y1, x0:x1 + 1], a[y0:y1 + 1, x0], a[y0:y1 + 1, x1]))
                          for a in (far, med))
        if ring_a > 0 or ring_m > 16.0:
            raise RuntimeError(f"gutter bleed detected for U+{g['unicode']:04X}: maxA={ring_a} maxMed={ring_m}")
    return img, meta


def render_sdf(font_path: str, items: list[tuple[int, str]], atlas_w: int, atlas_h: int):
    """One-channel signed distance atlas of (key code point, text to render) pairs, by Pillow (raqm layout) and NumPy"""
    import numpy as np
    from PIL import Image, ImageDraw, ImageFont

    pil_font = ImageFont.truetype(font_path, EM_SIZE * 4, layout_engine=ImageFont.Layout.RAQM)
    arr = np.zeros((atlas_h, atlas_w), dtype=np.uint8)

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
        if cur_x + aw + OUTER_PADDING >= atlas_w:
            cur_x = OUTER_PADDING
            cur_y += row_h + OUTER_PADDING * 2
            row_h = 0
        if cur_y + ah + OUTER_PADDING >= atlas_h:
            raise RuntimeError(f"the characters do not fit {atlas_w}x{atlas_h}")
        arr[cur_y : cur_y + ah, cur_x : cur_x + aw] = sd_small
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

    return Image.fromarray(arr), {"glyphs": glyphs}


def extract_kerning(font_path: str, cps: list[int]) -> list[tuple[int, int, float]]:
    """Extract GPOS kerning pairs without contextual ligatures (calt/liga/dlig)."""
    from PIL import ImageFont

    f = ImageFont.truetype(font_path, 2048)
    features = ["-calt", "-liga", "-dlig", "kern"]
    # Spaces have no kerning. Keep digits completely unkerned so tabular numeric alignment never shifts.
    digit_set = set(range(ord("0"), ord("9") + 1))
    valid_cps = [cp for cp in cps if cp not in (0x20, 0xA0) and cp not in digit_set]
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


# The letters Name Entry accepts (platform/menu.c ne_is_arabic): hamza .. ghain, faa .. yaa
ARABIC_LETTERS = set(range(0x0621, 0x063B)) | set(range(0x0641, 0x064B))
ARABIC_MARKS = (0x060C, 0x061B, 0x061F)   # comma, semicolon, question mark
AR_ATLAS_W = 512
AR_ATLAS_H = 512


def arabic_items() -> list[tuple[int, str]]:
    """(presentation form, text that makes the font draw it) for every Arabic presentation form (FE80..FEFC, FBE8, FBE9) whose
    letters Name Entry accepts: the form's letter(s) with a zero-width joiner on each joining side. Then the marks."""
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
    return items + [(cp, chr(cp)) for cp in ARABIC_MARKS]


# ---------------------------------------------------------------------- headers
def font_file(header: str, given: str | None) -> str:
    """the pinned font's path; another file is refused"""
    name, address, file, sha, system = FONTS[header]
    path = given or system
    where = f"{name} is the file {file} (SHA-256 {sha})\nfrom {address}"
    if not path or not os.path.exists(path):
        raise SystemExit(f"font not found: {path or file}\n{where}")
    with open(path, "rb") as f:
        got = hashlib.sha256(f.read()).hexdigest()
    if got != sha:
        raise SystemExit(f"{path}: SHA-256 {got}: not the pinned font\n{where}")
    return path


def glyph_rows(meta, atlas_w: int, atlas_h: int) -> list[tuple]:
    """(code point, advance, box round the baseline's start in em, box in the atlas 0..1), by code point"""
    rows = []
    for g in sorted(meta["glyphs"], key=lambda g: g["unicode"]):
        pb, ab = g.get("planeBounds"), g.get("atlasBounds")
        box = (0.0,) * 8
        if pb and ab:
            box = (pb["left"], pb["top"], pb["right"], pb["bottom"],
                   ab["left"] / atlas_w, ab["top"] / atlas_h, ab["right"] / atlas_w, ab["bottom"] / atlas_h)
        rows.append((g["unicode"], g["advance"], *box))
    return rows


def write_header(header: str, option: str, about: list[str], made_with: str, infix: str, defines: list[tuple], rows, planes: bytes,
                 kerns=None):
    """infix: "", "zh" or "ar" of MENU_FONT_*, ui_font_*. planes: the atlas, one channel after the other"""
    packed = lz4_compress_block(planes)
    if lz4_decompress_block(packed, len(planes)) != planes:
        raise AssertionError("LZ4 round-trip verification failed")
    name, address, file, sha, _ = FONTS[header]
    up, low = f"MENU_FONT_{infix.upper()}_" if infix else "MENU_FONT_", f"ui_font_{infix}_" if infix else "ui_font_"
    defines = defines + [("GLYPH_COUNT", str(len(rows)))]
    if kerns is not None:
        defines.append(("KERN_COUNT", str(len(kerns))))
    defines += [("PLANE_BYTES" if infix else "RAW_BYTES", str(len(planes))), ("LZ4_BYTES", str(len(packed)))]
    lines = [
        f"/* Generated by tools/gen_menu_font.py{option} from {file}: do not edit.",
        f" * Font: {name} (SIL Open Font License 1.1, packaging/licenses/).",
        f" *   {address}",
        f" *   SHA-256 {sha}",
        f" * Made with {made_with}.",
        *(f" * {a}" for a in about),
        f" * Payload: one LZ4 block, {len(packed)} B (raw {len(planes)} B).",
        " */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        *(f"#define {up + k:<24} {v}" for k, v in defines),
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
        f"static const UiGlyph {low}glyphs[{len(rows)}] = {{",
        *(f"    {{ 0x{r[0]:04X}u, " + ", ".join(f"{v:.6f}f" for v in r[1:]) + " }," for r in rows),
        "};",
        "",
    ]
    if kerns is not None:
        lines += [f"static const UiKern {low}kerns[{len(kerns)}] = {{",
                  *(f"    {{ 0x{(a << 16) | b:08X}u, {k:.6f}f }}," for a, b, k in kerns), "};", ""]
    lines.append(f"static const unsigned char {low}atlas_lz4[{len(packed)}] = {{")
    for off in range(0, len(packed), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in packed[off:off + 16]) + ",")
    lines += ["};", ""]
    path = os.path.join(ROOT, "native", "platform", header)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"wrote {path}: {len(rows)} characters, {len(packed)} B packed, {len(planes)} B raw")


def main_latin(font_arg: str | None, preview_path: str | None):
    from PIL import ImageFont

    font_path = font_file("menu_font.h", font_arg)
    cps = expand_charset()
    baked = run_msdf_atlas_gen(font_path, cps, "mtsdf", EM_SIZE, ATLAS_W, ATLAS_H)
    if not baked:
        raise RuntimeError(f"{len(cps)} characters do not fit {ATLAS_W}x{ATLAS_H}")
    img, meta = baked
    if preview_path:
        img.save(preview_path)

    # Measure H cap-height cleanly via Pillow at 2048 upem
    h_box = ImageFont.truetype(font_path, 2048).getbbox("H", anchor="ls")
    rows = glyph_rows(meta, ATLAS_W, ATLAS_H)
    digits = range(ord("0"), ord("9") + 1)
    tab_adv = max(r[1] for r in rows if r[0] in digits)
    for i, (cp, adv, pl, pt, pr, *rest) in enumerate(rows):
        if cp in digits:   # all digits as wide as the widest, in the middle
            dx = 0.5 * (tab_adv - adv)
            rows[i] = (cp, tab_adv, pl + dx, pt, pr + dx, *rest)
    raw = img.tobytes("raw", "RGBA")
    metrics = meta["metrics"]
    write_header(
        "menu_font.h", "",
        ["Digits: the widest one's advance for all (the script's, not the font's).",
         f"Atlas: {ATLAS_W}x{ATLAS_H} RGBA8 MTSDF ({EM_SIZE}px em, pxrange={PX_RANGE}, padding={OUTER_PADDING}), "
         "planar [R|G|B|A]."],
        msdf_atlas_gen()[1], "",
        [("ATLAS_W", str(ATLAS_W)), ("ATLAS_H", str(ATLAS_H)), ("SIZE", f"{EM_SIZE}.0f"), ("PX_RANGE", f"{PX_RANGE}.0f"),
         ("ASCENDER", f"{metrics['ascender']:.6f}f"), ("DESCENDER", f"{metrics['descender']:.6f}f"),
         ("CAP_HEIGHT", f"{-h_box[1] / 2048.0:.6f}f"), ("LINE_HEIGHT", f"{metrics['lineHeight']:.6f}f"),
         ("TAB_ADV", f"{tab_adv:.6f}f")],
        rows, b"".join(raw[c::4] for c in range(4)), extract_kerning(font_path, cps))


def main_chinese(font_arg: str | None, preview_path: str | None):
    font_path = font_file("menu_font_zh.h", font_arg)
    cps = chinese_charset()
    baked, height = None, 0
    while not baked:
        height += 16
        if height > ZH_ATLAS_MAX_H:
            raise RuntimeError(f"{len(cps)} characters do not fit {ZH_ATLAS_W}x{ZH_ATLAS_MAX_H}")
        baked = run_msdf_atlas_gen(font_path, cps, "sdf", ZH_EM_SIZE, ZH_ATLAS_W, height)
    img, meta = baked
    if preview_path:
        img.save(preview_path)
    write_header(
        "menu_font_zh.h", " --chinese",
        ["Characters: those of translations/menu/ (zh.po, the glossary) that menu_font.h lacks.",
         f"Atlas: {ZH_ATLAS_W}x{height} one-channel SDF ({ZH_EM_SIZE}px em, pxrange={PX_RANGE}, padding={OUTER_PADDING})."],
        msdf_atlas_gen()[1], "zh",
        [("ATLAS_W", str(ZH_ATLAS_W)), ("ATLAS_H", str(height)), ("SIZE", f"{ZH_EM_SIZE}.0f"), ("PX_RANGE", f"{PX_RANGE}.0f")],
        glyph_rows(meta, ZH_ATLAS_W, height), img.tobytes())


def main_arabic(font_arg: str | None, preview_path: str | None):
    import PIL
    from PIL import Image, ImageDraw, ImageFont, features

    if not features.check("raqm"):
        raise RuntimeError("Pillow without raqm (libraqm / HarfBuzz / FriBiDi): it cannot choose the contextual forms")
    font_path = font_file("menu_font_ar.h", font_arg)
    items = arabic_items()
    img, meta = render_sdf(font_path, items, AR_ATLAS_W, AR_ATLAS_H)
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

    write_header(
        "menu_font_ar.h", " --arabic",
        ["The Arabic letters' presentation forms for the menu and Name Entry, drawn as the font's own contextual",
         "glyphs (its GSUB, through HarfBuzz). Keys: Arabic Presentation Forms-B code points (U+FE80..U+FEFC) and",
         "alef maksura's initial and medial forms (U+FBE8, U+FBE9), unused: rtl_core.h gives alef maksura only its",
         "isolated and final forms, as the game's fonts have no others. Also the comma, semicolon and question mark",
         "(U+060C, U+061B, U+061F).",
         f"Atlas: {AR_ATLAS_W}x{AR_ATLAS_H} one-channel SDF ({EM_SIZE}px em, pxrange={PX_RANGE}, "
         f"padding={OUTER_PADDING})."],
        f"Pillow {PIL.__version__} (FreeType {features.version('freetype2')}, raqm {features.version('raqm')})", "ar",
        [("ATLAS_W", str(AR_ATLAS_W)), ("ATLAS_H", str(AR_ATLAS_H)), ("SIZE", f"{EM_SIZE}.0f"), ("PX_RANGE", f"{PX_RANGE}.0f")],
        glyph_rows(meta, AR_ATLAS_W, AR_ATLAS_H), img.tobytes())


def main(args: list[str]) -> int:
    kind, preview, font = main_latin, None, None
    args = list(args)
    while args:
        a = args.pop(0)
        if a == "--chinese":
            kind = main_chinese
        elif a == "--arabic":
            kind = main_arabic
        elif a == "--preview" and args:
            preview = args.pop(0)
        elif a.startswith("-") or font:
            print(__doc__, file=sys.stderr)
            return 2
        else:
            font = a
    kind(font, preview)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
