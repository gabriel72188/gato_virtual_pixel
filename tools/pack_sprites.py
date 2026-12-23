import os
import struct
import zlib

ASSETS_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets")
SRC_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "src")


def paeth(a, b, c):
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def decode_png_rgba(path):
    with open(path, "rb") as f:
        data = f.read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"Not a PNG: {path}"
    pos = 8
    idat = bytearray()
    width = height = bit_depth = color_type = 0
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        ctype = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", chunk)
            assert bit_depth == 8 and color_type == 6 and interlace == 0, (
                f"Unsupported PNG format in {path}: bd={bit_depth}, ct={color_type}, interlace={interlace}"
            )
        elif ctype == b"IDAT":
            idat.extend(chunk)
        elif ctype == b"IEND":
            break

    raw = zlib.decompress(bytes(idat))
    bpp = 4
    stride = width * bpp
    pixels = bytearray(height * stride)
    src = 0
    for y in range(height):
        ftype = raw[src]
        src += 1
        row_start = y * stride
        prev_start = (y - 1) * stride
        for x in range(stride):
            v = raw[src]
            src += 1
            a = pixels[row_start + x - bpp] if x >= bpp else 0
            b = pixels[prev_start + x] if y > 0 else 0
            c = pixels[prev_start + x - bpp] if (x >= bpp and y > 0) else 0
            if ftype == 0:
                val = v
            elif ftype == 1:
                val = (v + a) & 0xFF
            elif ftype == 2:
                val = (v + b) & 0xFF
            elif ftype == 3:
                val = (v + ((a + b) >> 1)) & 0xFF
            elif ftype == 4:
                val = (v + paeth(a, b, c)) & 0xFF
            else:
                raise ValueError(f"Unknown PNG filter {ftype}")
            pixels[row_start + x] = val
    return width, height, bytes(pixels)


def rgba_to_premul_bgra(r, g, b, a):
    if a == 0:
        return 0
    pr = (r * a + 127) // 255
    pg = (g * a + 127) // 255
    pb = (b * a + 127) // 255
    return (a << 24) | (pr << 16) | (pg << 8) | pb


def build_ico_bmp_entry(size, rgba_31, w31, h31):
    # Create a centered square RGBA image of `size x size`
    # For 32x32: place 31x31 centered (+0, +1). For 16x16: nearest-neighbor crop/scale of bounding box.
    # Find tight bounding box of the 31x31 sprite first
    min_x, min_y, max_x, max_y = w31, h31, 0, 0
    for y in range(h31):
        for x in range(w31):
            a = rgba_31[(y * w31 + x) * 4 + 3]
            if a > 0:
                min_x = min(min_x, x)
                min_y = min(min_y, y)
                max_x = max(max_x, x)
                max_y = max(max_y, y)
    bw = max_x - min_x + 1
    bh = max_y - min_y + 1
    bsize = max(bw, bh)

    # Bottom-up BGRA pixels for ICO DIB
    dib_pixels = bytearray(size * size * 4)
    mask_stride = ((size + 31) // 32) * 4
    and_mask = bytearray(size * mask_stride)

    for dy in range(size):
        for dx in range(size):
            if size >= 32:
                # Fit bounding box nicely with 2px margin
                margin = 2 if size == 32 else 4
                inner = size - margin * 2
                sx = min_x + int((dx - margin) * bsize / inner) - (bsize - bw) // 2
                sy = min_y + int((dy - margin) * bsize / inner) - (bsize - bh) // 2
                if dx < margin or dx >= size - margin or dy < margin or dy >= size - margin:
                    r = g = b = a = 0
                elif 0 <= sx < w31 and 0 <= sy < h31:
                    idx = (sy * w31 + sx) * 4
                    r, g, b, a = rgba_31[idx:idx + 4]
                else:
                    r = g = b = a = 0
            else:
                # 16x16: map tight bounding box directly to 16x16
                sx = min_x + int(dx * bsize / size) - (bsize - bw) // 2
                sy = min_y + int(dy * bsize / size) - (bsize - bh) // 2
                if 0 <= sx < w31 and 0 <= sy < h31:
                    idx = (sy * w31 + sx) * 4
                    r, g, b, a = rgba_31[idx:idx + 4]
                else:
                    r = g = b = a = 0

            # Bottom-up row in DIB
            by = size - 1 - dy
            out_idx = (by * size + dx) * 4
            dib_pixels[out_idx + 0] = b
            dib_pixels[out_idx + 1] = g
            dib_pixels[out_idx + 2] = r
            dib_pixels[out_idx + 3] = a
            if a == 0:
                and_mask[by * mask_stride + (dx >> 3)] |= (0x80 >> (dx & 7))

    # BITMAPINFOHEADER (40 bytes): height is 2*size (XOR + AND)
    header = struct.pack(
        "<IIIHHIIIIII",
        40,
        size,
        size * 2,
        1,
        32,
        0,
        len(dib_pixels) + len(and_mask),
        0,
        0,
        0,
        0,
    )
    return header + bytes(dib_pixels) + bytes(and_mask)


def write_ico(path, sit_frame0_rgba):
    sizes = [16, 32, 48]
    entries = [build_ico_bmp_entry(s, sit_frame0_rgba, 31, 31) for s in sizes]
    out = bytearray()
    out.extend(struct.pack("<HHH", 0, 1, len(sizes)))
    offset = 6 + 16 * len(sizes)
    for s, data in zip(sizes, entries):
        out.extend(struct.pack("<BBBBHHII", s if s < 256 else 0, s if s < 256 else 0, 0, 0, 1, 32, len(data), offset))
        offset += len(data)
    for data in entries:
        out.extend(data)
    with open(path, "wb") as f:
        f.write(out)


def main():
    os.makedirs(SRC_DIR, exist_ok=True)
    specs = [
        ("SIT", "sit.png"),
        ("SIT_LICK_IN", "sit_lick_in.png"),
        ("SIT_LICK", "sit_lick.png"),
        ("SIT_LICK_OUT", "sit_lick_out.png"),
        ("SIT_GAFAS_IN", "sit_gafas_in.png"),
        ("SIT_GAFAS", "sit_gafas.png"),
        ("SIT_GAFAS_BRILLO", "sit_gafas_brillo.png"),
        ("SIT_GAFAS_OUT", "sit_gafas_out.png"),
        ("STAND", "stand.png"),
        ("MOTO", "moto.png"),
        ("LOAF", "loaf.png"),
        ("LOAF_BLINK", "loaf_blink.png"),
        ("LOAF_FACE", "loaf_face.png"),
        ("LOAF_SQUISH", "loaf_squish.png"),
        ("LOAF_SLEEP", "loaf_sleep.png"),
        ("SLEEP_BELLY", "sleep_belly.png"),
        ("SLEEP_BELLY_FACE_DOWN", "sleep_belly_face_down.png"),
        ("SLEEP_BELLY_FACE_UP", "sleep_belly_face_up.png"),
        ("SLEEP_BELLY_FRONT_PAWS", "sleep_belly_front_paws.png"),
        ("SLEEP_BELLY_BACK_PAW", "sleep_belly_back_paw.png"),
        ("UNICORN_IN", "unicorn_in.png"),
        ("UNICORN_IDLE", "unicorn_idle.png"),
        ("UNICORN_FLY", "unicorn_fly.png"),
        ("UNICORN_MANE", "unicorn_mane.png"),
        ("UNICORN_OUT", "unicorn_out.png"),
        ("FLY", "fly.png"),
    ]

    palette = [0x00000000]  # index 0 = transparent
    color_to_idx = {0x00000000: 0}
    packed_anims = {}
    frame_counts = {}
    bottom_margins = {}
    sit_frame0_rgba = None

    for name, filename in specs:
        w, h, rgba = decode_png_rgba(os.path.join(ASSETS_DIR, filename))
        assert h == 31 and (w % 31 == 0) and w >= 31, f"Unexpected dimensions for {filename}: {w}x{h}"
        num_frames = w // 31
        frame_counts[name] = num_frames
        frames = []
        max_y_overall = 0
        min_y_overall = 31
        min_x_overall = 31
        max_x_overall = 0

        for f_idx in range(num_frames):
            frame_indices = []
            frame_rgba = bytearray(31 * 31 * 4)
            for y in range(31):
                for x in range(31):
                    src_x = f_idx * 31 + x
                    p = (y * w + src_x) * 4
                    r, g, b, a = rgba[p:p + 4]
                    dst_p = (y * 31 + x) * 4
                    frame_rgba[dst_p:dst_p + 4] = bytes((r, g, b, a))
                    c = rgba_to_premul_bgra(r, g, b, a)
                    if a > 0:
                        max_y_overall = max(max_y_overall, y)
                        min_y_overall = min(min_y_overall, y)
                        min_x_overall = min(min_x_overall, x)
                        max_x_overall = max(max_x_overall, x)
                    if c not in color_to_idx:
                        color_to_idx[c] = len(palette)
                        palette.append(c)
                    frame_indices.append(color_to_idx[c])
            frames.append(frame_indices)
            if name == "SIT" and f_idx == 0:
                sit_frame0_rgba = bytes(frame_rgba)

        packed_anims[name] = frames
        bottom_margins[name] = 30 - max_y_overall
        print(
            f"{name}: {num_frames} frames, bbox=({min_x_overall},{min_y_overall})-({max_x_overall},{max_y_overall}), "
            f"bottom_margin={bottom_margins[name]}px"
        )

    assert len(palette) <= 256, f"Too many palette colors: {len(palette)}"
    print(f"Total unique palette colors (including transparent): {len(palette)}")

    # Generate gato.ico from sit.png frame 0
    ico_path = os.path.join(ASSETS_DIR, "gato.ico")
    write_ico(ico_path, sit_frame0_rgba)
    print(f"Wrote {ico_path} ({os.path.getsize(ico_path)} bytes)")

    # Write src/sprites.h
    header_path = os.path.join(SRC_DIR, "sprites.h")
    lines = []
    lines.append("/* Auto-generated by tools/pack_sprites.py - do not edit manually */")
    lines.append("#ifndef GATO_SPRITES_H")
    lines.append("#define GATO_SPRITES_H")
    lines.append("")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("#define SPRITE_W 31")
    lines.append("#define SPRITE_H 31")
    lines.append("#define SPRITE_PIXELS (SPRITE_W * SPRITE_H)")
    lines.append("")
    for name, _ in specs:
        lines.append(f"#define FRAMES_{name} {frame_counts[name]}")
        lines.append(f"#define BOTTOM_PAD_{name} {bottom_margins[name]}")
    lines.append("")
    lines.append(f"static const uint32_t SPRITE_PALETTE[{len(palette)}] = {{")
    for i in range(0, len(palette), 8):
        chunk = ", ".join(f"0x{c:08X}u" for c in palette[i:i + 8])
        lines.append(f"    {chunk},")
    lines.append("};")
    lines.append("")

    for name, _ in specs:
        lines.append(f"static const uint8_t SPRITE_{name}[FRAMES_{name}][SPRITE_PIXELS] = {{")
        for f_idx, frame in enumerate(packed_anims[name]):
            lines.append("    {")
            for row in range(0, len(frame), 31):
                chunk = ",".join(str(v) for v in frame[row:row + 31])
                lines.append(f"        {chunk},")
            lines.append("    },")
        lines.append("};")
        lines.append("")

    lines.append("#endif /* GATO_SPRITES_H */")
    lines.append("")

    with open(header_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"Wrote {header_path} ({os.path.getsize(header_path)} bytes)")


if __name__ == "__main__":
    main()
