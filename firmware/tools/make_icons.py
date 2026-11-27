#!/usr/bin/env python3
"""기기 아이콘 SVG를 LVGL용 A8(투명도만 있는) 비트맵 C 파일로 바꾼다.

사용법 (macOS, firmware 폴더에서):
    python3 tools/make_icons.py

tools/icons/*.svg 를 읽어 main/ui_icons_data.c 를 다시 만든다.
SVG를 그림으로 바꾸는 데 macOS에 들어 있는 qlmanage와 sips를 쓴다. 다른 파이썬 패키지는 필요 없다.

아이콘은 Font Awesome Free 6.7.2 (https://fontawesome.com), CC BY 4.0 라이선스다.
"""
import math
import pathlib
import struct
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ICON_DIR = ROOT / "tools" / "icons"
OUTPUT = ROOT / "main" / "ui_icons_data.c"

# 아이콘이 들어갈 상자 (ui_widgets.h의 UI_ICON_WIDTH, UI_ICON_HEIGHT와 같아야 한다)
BOX_WIDTH = 72
BOX_HEIGHT = 60
RENDER_SIZE = 1024

# 그대로 쓰는 아이콘: (C 이름, SVG 파일 이름)
ICONS = [
    ("windows", "windows"),
    ("apple", "apple"),
    ("android", "android"),
]
# iOS 아이콘은 태블릿의 화면 자리에 애플 로고를 넣어 만든다
IOS_FRAME = "tablet-screen-button"
IOS_LOGO = "apple"
# 로고가 태블릿 화면(빈 자리)에서 차지하는 비율
IOS_LOGO_FILL = 0.72

# 빛 번짐을 같이 만드는 아이콘 (맥, iOS). 아이콘 모양을 흐리게 번지게 한 그림이고, 아이콘 뒤에 깐다.
GLOW_ICONS = ["apple", "ios"]
# 아이콘 바깥으로 번지는 폭 (ui_widgets.h의 UI_ICON_GLOW_PAD와 같아야 한다)
GLOW_PAD = 10
GLOW_SIGMA = 3.5
# 번진 빛의 세기. 아이콘 가장자리 바로 바깥이 이 값의 절반쯤이 된다.
GLOW_GAIN = 0.85


def render_coverage(svg, workdir):
    """SVG를 그려 '잉크가 있는 정도'(0.0~1.0)의 2차원 목록으로 돌려준다."""
    subprocess.run(["qlmanage", "-t", "-s", str(RENDER_SIZE), "-o", str(workdir), str(svg)],
                   check=True, capture_output=True)
    png = workdir / (svg.name + ".png")
    bmp = workdir / (svg.stem + ".bmp")
    subprocess.run(["sips", "-s", "format", "bmp", str(png), "--out", str(bmp)], check=True, capture_output=True)

    data = bmp.read_bytes()
    offset, = struct.unpack_from("<I", data, 10)
    width, height, _, bpp = struct.unpack_from("<iiHH", data, 18)
    channels = bpp // 8
    assert channels in (3, 4), f"지원하지 않는 BMP 형식: {bpp}비트"
    stride = (width * channels + 3) & ~3
    top_down = height < 0
    height = abs(height)

    rows = []
    for y in range(height):
        source_y = y if top_down else height - 1 - y
        base = offset + source_y * stride
        row = []
        for x in range(width):
            b, g, r = data[base + x * channels: base + x * channels + 3]
            alpha = data[base + x * channels + 3] / 255 if channels == 4 else 1.0
            # 검은 그림, 흰(또는 투명) 배경
            row.append((1.0 - (r + g + b) / 765) * alpha)
        rows.append(row)
    return rows


def crop(rows):
    """그림이 있는 부분만 잘라 낸다."""
    ys = [y for y, row in enumerate(rows) if max(row) > 0.02]
    xs = [x for x in range(len(rows[0])) if max(row[x] for row in rows) > 0.02]
    return [row[xs[0]:xs[-1] + 1] for row in rows[ys[0]:ys[-1] + 1]]


def resize(rows, width, height):
    """면적 평균으로 줄인다."""
    source_h, source_w = len(rows), len(rows[0])
    out = []
    for y in range(height):
        y0, y1 = y * source_h / height, (y + 1) * source_h / height
        line = []
        for x in range(width):
            x0, x1 = x * source_w / width, (x + 1) * source_w / width
            total = area = 0.0
            for sy in range(int(y0), min(source_h, int(y1) + 1)):
                wy = min(y1, sy + 1) - max(y0, sy)
                if wy <= 0:
                    continue
                for sx in range(int(x0), min(source_w, int(x1) + 1)):
                    wx = min(x1, sx + 1) - max(x0, sx)
                    if wx <= 0:
                        continue
                    total += rows[sy][sx] * wx * wy
                    area += wx * wy
            line.append(min(255, round(255 * total / area)))
        out.append(line)
    return out


def fit(art, box_width, box_height):
    """그림을 상자에 맞는 크기로 줄여 0~255 값의 2차원 목록으로 돌려준다."""
    scale = min(box_width / len(art[0]), box_height / len(art))
    return resize(art, max(1, round(len(art[0]) * scale)), max(1, round(len(art) * scale)))


def screen_hole(pixels):
    """태블릿 그림에서 화면(가운데의 빈 사각형)의 범위를 (x0, y0, x1, y1)로 찾는다. x1, y1은 포함하지 않는다."""
    height, width = len(pixels), len(pixels[0])
    cx, cy = width // 2, height * 2 // 5  # 화면은 가운데보다 조금 위에 있다
    assert pixels[cy][cx] < 32, "태블릿 그림의 가운데가 비어 있지 않다"
    x0 = x1 = cx
    while x0 > 0 and pixels[cy][x0 - 1] < 32:
        x0 -= 1
    while x1 < width and pixels[cy][x1] < 32:
        x1 += 1
    y0 = y1 = cy
    while y0 > 0 and pixels[y0 - 1][cx] < 32:
        y0 -= 1
    while y1 < height and pixels[y1][cx] < 32:
        y1 += 1
    return x0, y0, x1, y1


def compose_ios(frame_art, logo_art):
    """태블릿의 화면 자리에 로고를 넣는다."""
    pixels = fit(frame_art, BOX_WIDTH, BOX_HEIGHT)
    x0, y0, x1, y1 = screen_hole(pixels)
    logo = fit(logo_art, (x1 - x0) * IOS_LOGO_FILL, (y1 - y0) * IOS_LOGO_FILL)
    left = x0 + (x1 - x0 - len(logo[0])) // 2
    top = y0 + (y1 - y0 - len(logo)) // 2
    for y, row in enumerate(logo):
        for x, value in enumerate(row):
            pixels[top + y][left + x] = max(pixels[top + y][left + x], value)
    return pixels


def glow(pixels):
    """아이콘을 사방으로 GLOW_PAD만큼 넓힌 뒤 가우시안으로 흐리게 한다."""
    radius = math.ceil(GLOW_SIGMA * 3)
    kernel = [math.exp(-(i * i) / (2 * GLOW_SIGMA * GLOW_SIGMA)) for i in range(-radius, radius + 1)]
    total = sum(kernel)
    kernel = [k / total for k in kernel]

    width, height = len(pixels[0]) + 2 * GLOW_PAD, len(pixels) + 2 * GLOW_PAD
    padded = [[0.0] * width for _ in range(height)]
    for y, row in enumerate(pixels):
        for x, value in enumerate(row):
            padded[y + GLOW_PAD][x + GLOW_PAD] = float(value)

    def blur_rows(rows):
        out = []
        for row in rows:
            n = len(row)
            out.append([sum(k * row[x + i - radius] for i, k in enumerate(kernel) if 0 <= x + i - radius < n)
                        for x in range(n)])
        return out

    blurred = blur_rows(padded)
    blurred = [list(col) for col in zip(*blur_rows([list(col) for col in zip(*blurred)]))]
    return [[min(255, round(v * GLOW_GAIN)) for v in row] for row in blurred]


def main():
    parts = [
        "/*\n"
        " * 기기 아이콘 비트맵. tools/make_icons.py가 만든 파일이다. 직접 고치지 않는다.\n"
        " *\n"
        " * 아이콘: Font Awesome Free 6.7.2 by @fontawesome - https://fontawesome.com\n"
        " * 라이선스: https://fontawesome.com/license/free (Icons: CC BY 4.0)\n"
        " * Copyright 2024 Fonticons, Inc. 크기를 줄여 투명도 비트맵으로 바꿨다.\n"
        " * iOS 아이콘은 태블릿 아이콘의 화면 자리에 애플 로고를 넣어 만든 것이다 (원본을 고친 것).\n"
        " * 이름이 _glow로 끝나는 것은 아이콘을 흐리게 번지게 한 빛 그림이다 (원본을 고친 것).\n"
        " * Windows, Apple, Android 로고는 각 회사의 상표다.\n"
        " */\n"
        '#include "ui_widgets.h"\n'
    ]
    with tempfile.TemporaryDirectory() as tmp:
        def load(stem):
            return crop(render_coverage(ICON_DIR / f"{stem}.svg", pathlib.Path(tmp)))

        bitmaps = [(name, fit(load(stem), BOX_WIDTH, BOX_HEIGHT)) for name, stem in ICONS]
        bitmaps.append(("ios", compose_ios(load(IOS_FRAME), load(IOS_LOGO))))
        by_name = dict(bitmaps)
        bitmaps += [(f"{name}_glow", glow(by_name[name])) for name in GLOW_ICONS]

        for name, pixels in bitmaps:
            width, height = len(pixels[0]), len(pixels)

            lines = [", ".join(f"0x{v:02x}" for v in row) + "," for row in pixels]
            parts.append(
                f"\nstatic const uint8_t {name}_map[] = {{\n    " + "\n    ".join(lines) + "\n};\n\n"
                f"const lv_image_dsc_t ui_icon_{name} = {{\n"
                "    .header = {\n"
                "        .magic = LV_IMAGE_HEADER_MAGIC,\n"
                "        .cf = LV_COLOR_FORMAT_A8,\n"
                f"        .w = {width},\n"
                f"        .h = {height},\n"
                f"        .stride = {width},\n"
                "    },\n"
                f"    .data_size = sizeof({name}_map),\n"
                f"    .data = {name}_map,\n"
                "};\n"
            )
            print(f"{name}: {width}x{height}")
    OUTPUT.write_text("".join(parts), encoding="utf-8")
    print(f"wrote {OUTPUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
