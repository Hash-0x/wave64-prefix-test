"""Lossless PNG export for the two frames rendered by the WARP executable."""
import struct
import sys
import zlib
from pathlib import Path


def read_frame(path):
    magic, dims, maxval, rgb = path.read_bytes().split(b"\n", 3)
    width, height = map(int, dims.split())
    if (magic != b"P6" or maxval != b"255" or not 1 <= width <= 4096
            or not 1 <= height <= 4096 or len(rgb) != 3 * width * height):
        raise ValueError(f"invalid RGB8 frame: {path}")
    return width, height, rgb


def save_png(path, width, height, rgb):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    stride = width * 3
    scanlines = b"".join(b"\0" + rgb[i:i + stride] for i in range(0, len(rgb), stride))
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                     + chunk(b"IDAT", zlib.compress(scanlines, 9)) + chunk(b"IEND", b""))


def main(folder):
    width, height, before = read_frame(folder / "antes.ppm")
    other_width, other_height, after = read_frame(folder / "despues.ppm")
    if (width, height) != (other_width, other_height):
        raise ValueError("frames must have the same size")
    save_png(folder / "antes.png", width, height, before)
    save_png(folder / "despues.png", width, height, after)
    # Stack rather than tile side by side for a phone-sized preview.
    gap = bytes((28, 26, 42)) * width * 6
    save_png(folder / "comparativa.png", width, height * 2 + 6, before + gap + after)


def verify_texture_frames(folder, baseline):
    for name in ("antes.ppm", "despues.ppm"):
        width, height, reference = read_frame(baseline / name)
        if read_frame(folder / name) != (width, height, reference):
            raise ValueError(f"{name}: texture and buffer frames differ")
        w, h, edge = read_frame(folder / "borde" / name)
        if (w, h) != (width - 1, height - 1):
            raise ValueError(f"{name}: unexpected edge frame size")
        crop = b"".join(reference[y * width * 3:(y * width + w) * 3] for y in range(h))
        if edge != crop:
            raise ValueError(f"{name}: texture edge frame differs from cropped buffer frame")
        print(f"{name}: {width * height}/{width * height} and {w * h}/{w * h} exact pixels")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 4) or (len(sys.argv) == 4 and sys.argv[2] != "--match-buffer"):
        sys.exit("usage: export_night_demo.py output-folder [--match-buffer buffer-folder]")
    target = Path(sys.argv[1])
    if len(sys.argv) == 4:
        verify_texture_frames(target, Path(sys.argv[3]))
    main(target)
