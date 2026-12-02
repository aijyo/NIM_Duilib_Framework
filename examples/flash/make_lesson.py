"""Generate the original triangle-path lesson with Python 3 and no external assets.

Coordinates below are stage pixels. The SWF wire format uses 20 twips per pixel.
The vector art and timeline can be redistributed under the repository's MIT license.
"""

import argparse
from math import cos, pi, sin
from pathlib import Path
import re
import struct


def u16(value):
    return struct.pack("<H", value)


def signed_width(values):
    return 1 + max((n if n >= 0 else ~n).bit_length() for n in values)


class Bits:
    """SWF shape records pack their fields most significant bit first."""

    def __init__(self):
        self.parts = []

    def write(self, value, width):
        if width:
            self.parts.append(format(value & ((1 << width) - 1), f"0{width}b"))

    def coordinates(self, values):
        width = signed_width(values)
        self.write(width, 5)
        for value in values:
            self.write(value, width)

    def data(self):
        bits = "".join(self.parts)
        bits += "0" * (-len(bits) % 8)
        return int(bits, 2).to_bytes(len(bits) // 8, "big")


def rect(left, right, top, bottom):
    bits = Bits()
    bits.coordinates((left, right, top, bottom))
    return bits.data()


def matrix(x=0, y=0):
    bits = Bits()
    bits.write(0, 2)  # No scale or skew.
    bits.coordinates((round(20 * x), round(20 * y)))
    return bits.data()


def tag(code, payload=b""):
    if len(payload) < 63:
        return u16(code << 6 | len(payload)) + payload
    return u16(code << 6 | 63) + struct.pack("<I", len(payload)) + payload


def polygon(character, color, points):
    points = [(round(x * 20), round(y * 20)) for x, y in points]
    xs, ys = zip(*points)
    bounds = rect(min(xs), max(xs), min(ys), max(ys))
    # One solid RGB fill, zero line styles, one fill-index bit.
    styles = b"\x01\x00" + bytes.fromhex(color) + b"\x00\x10"
    bits = Bits()
    bits.write(0b000101, 6)  # StyleChangeRecord with MoveTo and FillStyle1.
    bits.coordinates(points[0])
    bits.write(1, 1)
    for (x, y), (next_x, next_y) in zip(points, points[1:] + points[:1]):
        dx, dy = next_x - x, next_y - y
        width = max(2, signed_width((dx, dy)))
        bits.write(0b11, 2)  # StraightEdgeRecord.
        bits.write(width - 2, 4)
        bits.write(1, 1)  # General line, with both dx and dy.
        bits.write(dx, width)
        bits.write(dy, width)
    bits.write(0, 6)  # EndShapeRecord.
    return tag(2, u16(character) + bounds + styles + bits.data())


def circle(radius):
    return [(radius * cos(i * pi / 24), radius * sin(i * pi / 24)) for i in range(48)]


def place(depth, character, x, y, name=None):
    # PlaceObject2. A move without a character updates an existing instance.
    if character is None:
        return tag(26, b"\x05" + u16(depth) + matrix(x, y))
    record = u16(depth) + u16(character) + matrix(x, y)
    if name is not None:
        return tag(26, b"\x26" + record + name.encode("ascii") + b"\x00")
    return tag(26, b"\x06" + record)


def button(character, hit_shape, actions):
    # Hit-only geometry leaves the artwork under the button visible.
    record = b"\x08" + u16(hit_shape) + u16(1) + matrix()
    return tag(7, u16(character) + record + b"\x00" + actions + b"\x00")


def vertex_tone():
    # DefineSound: signed little-endian mono PCM, 16 bits at 22.05 kHz.
    rate = 22050
    count = rate // 10
    samples = [round(6800 * sin(2 * pi * 660 * i / rate) * sin(pi * i / (count - 1)) ** 2)
               for i in range(count)]
    return tag(14, u16(17) + b"\x3a" + struct.pack("<I", count)
               + struct.pack(f"<{count}h", *samples))


STOP = b"\x07"
PLAY = b"\x06"


def goto_frame(index):
    # ActionGotoFrame uses zero-based indices.
    return b"\x81\x02\x00" + u16(index)


def set_target(path):
    target = path.encode("ascii") + b"\x00"
    return b"\x8b" + u16(len(target)) + target


def push(value):
    # AVM1 ActionPush, with one string or signed-integer operand.
    operand = (b"\x00" + value.encode("ascii") + b"\x00" if isinstance(value, str)
               else b"\x07" + struct.pack("<i", value))
    return b"\x96" + u16(len(operand)) + operand


def apply_flashvars():
    """Use the optional per-movie URL parameters on the root timeline's first frame."""
    get_variable, get_member = b"\x1c", b"\x4e"
    to_number, set_property = b"\x4a", b"\x23"
    new_object, call_method, pop = b"\x40", b"\x52", b"\x17"
    operations = []
    for parameter, properties in (("transportX", [0]), ("transportY", [1]), ("transportScale", [2, 3])):
        number = push(parameter) + get_variable + to_number
        code = b"".join(push("transport") + push(index) + number + set_property for index in properties)
        operations.append((parameter, code))
    for parameter, child in (("transportColor", "background"), ("transportIconColor", "icon")):
        # new Color(transport[child]).setRGB(Number(parameter))
        number = push(parameter) + get_variable + to_number
        target = push("transport") + get_variable + push(child) + get_member
        color = target + push(1) + push("Color") + new_object
        code = number + push(1) + color + push("setRGB") + call_method + pop
        operations.append((parameter, code))
    actions = bytearray()
    for parameter, code in operations:
        # Test string length so a valid coordinate or color of "0" is applied.
        actions += push(parameter) + get_variable + push("length") + get_member + b"\x12"
        actions += b"\x9d\x02\x00" + u16(len(code)) + code  # ActionIf skips missing values.
    return tag(12, bytes(actions) + b"\x00")


def sprite(character, frames):
    timeline = b"".join(frame + tag(1) for frame in frames) + tag(0)
    return tag(39, u16(character) + u16(len(frames)) + timeline)


def playback_control(scale):
    # A stopped, two-frame sprite. Each icon owns the matching button action.
    # The icon is inside transport. "../.." reaches its containing lesson.
    pause = button(13, 16, goto_frame(1) + STOP + set_target("../..") + STOP)
    resume = button(14, 16, goto_frame(0) + STOP + set_target("../..") + PLAY)
    bars = place(2, 9, -4 * scale, 0) + place(3, 9, 4 * scale, 0)
    clear = b"".join(tag(28, u16(depth)) for depth in (2, 3, 4))  # RemoveObject2.
    icon = sprite(18, [bars + place(4, 13, 0, 0) + tag(12, STOP + b"\x00"),
                       clear + place(2, 7, 0, 0) + place(4, 14, 0, 0)])
    background = sprite(19, [place(1, 6, 0, 0)])
    transport = sprite(15, [place(1, 19, 0, 0, "background") + place(2, 18, 0, 0, "icon")])
    return pause + resume + icon + background + transport


def lesson(*, button_position="bottom-right", button_size=40, button_color="2E6757",
           icon_color="FFFFFF", button_margin=(26, 22)):
    width, height = 600, 300
    vertices = [(100, 225), (300, 55), (500, 225)]
    frames_per_side = 36
    scale = button_size / 40
    radius = button_size / 2
    hit_radius = max(radius + 3, 20)
    x_inset = max(radius + button_margin[0], hit_radius)
    y_inset = max(radius + button_margin[1], hit_radius)
    if button_size < 20 or x_inset > width / 2 or y_inset > height / 2:
        raise ValueError("Use a diameter of at least 20 pixels and margins that fit the stage corner.")
    corner_y, corner_x = button_position.split("-")
    button_x = x_inset if corner_x == "left" else width - x_inset
    button_y = y_inset if corner_y == "top" else height - y_inset

    def scaled(points):
        return [(x * scale, y * scale) for x, y in points]

    tags = [tag(9, bytes.fromhex("F7FAF7"))]
    tags.extend([
        polygon(1, "3F7867", vertices),
        polygon(2, "DFEEE4", [(111, 221), (300, 61), (489, 221)]),
        polygon(3, "2E6757", circle(12)),
        polygon(4, "FCFEFA", circle(7)),
        polygon(5, "D57939", circle(10)),
        polygon(6, button_color, circle(radius)),
        polygon(7, icon_color, scaled([(-4, -7), (7, 0), (-4, 7)])),
        polygon(8, "FFFFFF", circle(23)),
        polygon(9, icon_color, scaled([(-2, -7), (2, -7), (2, 7), (-2, 7)])),
        polygon(16, "FFFFFF", circle(hit_radius)),
        vertex_tone(),
    ])
    for i in range(3):
        actions = goto_frame(i * frames_per_side) + STOP
        actions += set_target("transport/icon") + goto_frame(1) + STOP
        tags.append(button(10 + i, 8, actions))
        # DefineButtonSound: only releasing the pointer inside the vertex plays the tone.
        tags.append(tag(17, u16(10 + i) + u16(0) * 3 + u16(17) + b"\x00"))
    tags.append(playback_control(scale))
    tags.extend([place(1, 1, 0, 0), place(2, 2, 0, 0)])
    for i, (x, y) in enumerate(vertices):
        tags.extend([place(3 + i, 3, x, y), place(6 + i, 4, x, y),
                     place(20 + i, 10 + i, x, y)])
    tags.append(place(23, 15, button_x, button_y, name="transport"))
    tags.append(apply_flashvars())
    for side, (x, y) in enumerate(vertices):
        next_x, next_y = vertices[(side + 1) % 3]
        for step in range(frames_per_side):
            t = step / frames_per_side
            first_frame = side == 0 and step == 0
            tags.append(place(15, 5 if first_frame else None,
                              x + (next_x - x) * t, y + (next_y - y) * t))
            tags.append(tag(1))  # ShowFrame.
    tags.append(tag(0))
    stage = rect(0, width * 20, 0, height * 20)
    body = stage + u16(24 << 8) + u16(frames_per_side * 3) + b"".join(tags)
    return b"FWS\x06" + struct.pack("<I", len(body) + 8) + body


def parse_margin(value):
    if not re.fullmatch(r"[0-9]+(,[0-9]+)?", value):
        raise argparse.ArgumentTypeError("Use one nonnegative margin or X,Y in stage pixels.")
    margins = tuple(int(n) for n in value.split(","))
    return margins * 2 if len(margins) == 1 else margins


def parse_color(value):
    if not re.fullmatch(r"#?[0-9a-fA-F]{6}", value):
        raise argparse.ArgumentTypeError("Use an RGB color such as #2E6757.")
    return value.lstrip("#")


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--button-position", choices=["top-left", "top-right", "bottom-left", "bottom-right"],
                        default="bottom-right", help="stage corner (default: bottom-right)")
    parser.add_argument("--button-size", type=int, default=40, help="button diameter in stage pixels")
    parser.add_argument("--button-color", type=parse_color, default="2E6757", help="button RGB color")
    parser.add_argument("--icon-color", type=parse_color, default="FFFFFF", help="play/pause icon RGB color")
    parser.add_argument("--button-margin", type=parse_margin, default=(26, 22), help="margin in pixels: N or X,Y")
    parser.add_argument("--output", type=Path, default=root / "bin/resources/themes/default/flash/lesson.swf")
    args = parser.parse_args()
    try:
        movie = lesson(button_position=args.button_position, button_size=args.button_size,
                       button_color=args.button_color, icon_color=args.icon_color, button_margin=args.button_margin)
    except ValueError as error:
        parser.error(str(error))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(movie)
