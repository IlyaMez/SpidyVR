"""Drive the simulated headset (apps/sim_headset.cpp): Spidy's own VR loop in the real game, no headset.

A VR session uses it when its manifest is asked for, and only then:

    python tools/run_game_vr.py --auto-launch --xr-runtime build/windows-ninja/spidy_sim_headset.json --stop-after 120
    python tools/sim_headset.py state                what the session shows: VR eyes or the game's screen
    python tools/sim_headset.py press menu           one press: a b x y menu trigger-l grip-r stick-l ...
    python tools/sim_headset.py press menu --hold 1  held for a second
    python tools/sim_headset.py stick l 0 1 --hold 2 the left stick pushed ahead for two seconds
    python tools/sim_headset.py head --yaw 30        the head turned 30 degrees to the left
    python tools/sim_headset.py picture NAME         both eyes as reports/sim-headset/NAME-0.png and -1.png

As a module: Headset() with .head, .hand, .press, .push, .picture and .state.
The layout mirrors include/spidy/sim_headset.hpp by offset; change both together.
"""
import argparse
import json
import math
import mmap
import pathlib
import struct
import time
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
MANIFEST = ROOT/'build/windows-ninja/spidy_sim_headset.json'
OUTPUT = ROOT/'reports/sim-headset'
MAPPING = 'Local\\SpidySimHeadset'
MAGIC, VERSION = 0x48535053, 1
INPUT_BYTES, OUTPUT_BYTES = 432, 152
HEAD, HANDS, HAND_BYTES, BUTTONS = 24, 52, 52, 156
FOCUSED, RECENTERS, PICTURES, PICTURE_PATH = 160, 164, 168, 172
TRIGGER, SQUEEZE, STICK, STICK_CLICK, TRACKED = 28, 32, 36, 44, 48
FACE = {'a': 1, 'b': 2, 'x': 4, 'y': 8, 'menu': 16}
LAYERS = {1: 'eyes', 2: 'screen', 4: 'hud'}
STATES = {0: 'none', 1: 'idle', 2: 'ready', 3: 'synchronized', 4: 'visible', 5: 'focused', 6: 'stopping'}
LEFT, RIGHT = 0, 1


def turn(axis, degrees):
    """A quaternion (x, y, z, w): `degrees` about `axis`."""
    n = math.sqrt(sum(v*v for v in axis))
    half = math.radians(degrees)/2
    return (*(v/n*math.sin(half) for v in axis), math.cos(half))


def times(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw*bx+ax*bw+ay*bz-az*by, aw*by-ax*bz+ay*bw+az*bx, aw*bz+ax*by-ay*bx+az*bw, aw*bw-ax*bx-ay*by-az*bz)


def pointing(yaw=0, pitch=0, roll=0):
    """The grip of a hand pointing ahead: its -y along `yaw` (left positive) and `pitch` (up positive), thumb up.

    OpenXR's grip has the hand's direction at -y and the thumb's side at -z (spidy::webShooter).
    """
    # The grip's -y to -z (ahead) and its -z to +y (the thumb up).
    ahead = turn((1, 0, 0), 90)
    return times(times(turn((0, 1, 0), yaw), turn((1, 0, 0), pitch)), times(turn((0, 0, 1), roll), ahead))


def save_png(path, width, height, rgba, shrink=1):
    """RGBA rows as an opaque PNG, every `shrink`-th pixel of them (no imaging package: a clone has none)."""
    rows = []
    for y in range(0, height-shrink+1, shrink):
        line = rgba[y*width*4:(y+1)*width*4]
        rgb = bytearray(len(range(0, width, shrink))*3)
        for c in range(3):
            rgb[c::3] = line[c::4*shrink]
        rows.append(b'\0'+bytes(rgb))

    def chunk(name, payload):
        return struct.pack('>I', len(payload))+name+payload+struct.pack('>I', zlib.crc32(name+payload))
    size = struct.pack('>2I5B', len(range(0, width, shrink)), len(rows), 8, 2, 0, 0, 0)
    pathlib.Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', size) +
                                   chunk(b'IDAT', zlib.compress(b''.join(rows), 3))+chunk(b'IEND', b''))


class Headset:
    """The simulated headset's shared memory. Made here if no session has yet, so a script can set the scene first."""

    def __init__(self, eye=(0, 0), hertz=0):
        self.memory = mmap.mmap(-1, INPUT_BYTES+OUTPUT_BYTES, tagname=MAPPING)
        magic, version = struct.unpack_from('<2I', self.memory, 0)
        if magic != MAGIC:
            struct.pack_into('<2I', self.memory, FOCUSED, 1, 0)
            self.head()
            self.rest()
            struct.pack_into('<2I', self.memory, 0, MAGIC, VERSION)
        elif version != VERSION:
            raise RuntimeError(f'The simulated headset speaks version {version}, this tool {VERSION}: rebuild')
        if any(eye) or hertz:
            struct.pack_into('<3I', self.memory, 8, *eye, hertz)

    def controllers(self, kind):
        struct.pack_into('<I', self.memory, 20, {'touch': 0, 'index': 1}[kind])

    def head(self, position=(0, 1.7, 0), yaw=0, pitch=0):
        struct.pack_into('<7f', self.memory, HEAD, *position, *times(turn((0, 1, 0), yaw), turn((1, 0, 0), pitch)))

    def _hand(self, hand, offset, layout, *values):
        struct.pack_into(layout, self.memory, HANDS+hand*HAND_BYTES+offset, *values)

    def hand(self, hand, position, orientation=None, tracked=True):
        self._hand(hand, 0, '<7f', *position, *(orientation or pointing()))
        self._hand(hand, TRACKED, '<I', int(tracked))

    def rest(self):
        """Hands down by the sides, clear of the phone's pocket, everything let go."""
        for hand, side in ((LEFT, -1), (RIGHT, 1)):
            self.hand(hand, (side*.3, 1.0, -.12), pointing(pitch=-60))
            self.stick(hand, 0, 0)
        self.release()

    def stick(self, hand, x, y):
        self._hand(hand, STICK, '<2f', x, y)

    def release(self):
        struct.pack_into('<I', self.memory, BUTTONS, 0)
        for hand in (LEFT, RIGHT):
            self._hand(hand, TRIGGER, '<2f', 0, 0)
            self._hand(hand, STICK_CLICK, '<I', 0)

    def set(self, control, down=True):
        """One control: a face button of FACE, or trigger, grip, stick with -l or -r."""
        if control in FACE:
            held = struct.unpack_from('<I', self.memory, BUTTONS)[0]
            held = held | FACE[control] if down else held & ~FACE[control]
            struct.pack_into('<I', self.memory, BUTTONS, held)
            return
        name, _, side = control.partition('-')
        hand = {'l': LEFT, 'r': RIGHT}[side]
        if name == 'stick':
            self._hand(hand, STICK_CLICK, '<I', int(down))
        else:
            self._hand(hand, {'trigger': TRIGGER, 'grip': SQUEEZE}[name], '<f', 1. if down else 0.)

    def press(self, *controls, hold=.12, after=.15):
        for control in controls:
            self.set(control)
        time.sleep(hold)
        for control in controls:
            self.set(control, False)
        time.sleep(after)

    def push(self, hand, x, y, hold=.15, after=.15):
        """A stick pushed and let go: a menu's step, or a walk of `hold` seconds."""
        self.stick(hand, x, y)
        time.sleep(hold)
        self.stick(hand, 0, 0)
        time.sleep(after)

    def focus(self, on=True):
        struct.pack_into('<I', self.memory, FOCUSED, int(on))

    def recenter(self):
        struct.pack_into('<I', self.memory, RECENTERS, struct.unpack_from('<I', self.memory, RECENTERS)[0]+1)

    def state(self):
        raw = self.memory[INPUT_BYTES:INPUT_BYTES+OUTPUT_BYTES]
        sessions, state, frames, submitted, late, layers, done, result = struct.unpack_from('<2I3Q3I', raw)
        haptics = struct.unpack_from('<2I4f', raw, 44)
        view = struct.unpack_from('<7f', raw, 68)
        fov = struct.unpack_from('<4f', raw, 96)
        screen = struct.unpack_from('<9f', raw, 112)
        return dict(session=bool(sessions), state=STATES.get(state, state), frames=frames, submitted=submitted, late=late,
                    shows=[name for bit, name in LAYERS.items() if layers & bit], pictures=done, picture_result=result,
                    haptics=haptics[:2], haptic_strength=haptics[2:4], haptic_seconds=haptics[4:6],
                    left_view=dict(position=view[:3], orientation=view[3:]), fov=fov,
                    screen=dict(position=screen[:3], orientation=screen[3:7], size=screen[7:]))

    def shows(self):
        return self.state()['shows']

    def picture(self, stem, timeout=5, shrink=1, eyes=(0, 1)):
        """The `eyes`' images of the next frame handed in, as PNG files `stem`-0.png and -1.png; `shrink` keeps
        every so many pixels a side."""
        stem = pathlib.Path(stem).resolve()
        stem.parent.mkdir(parents=True, exist_ok=True)
        path = str(stem).encode()
        if len(path) > 255:
            raise ValueError(f'Picture path too long: {stem}')
        self.memory[PICTURE_PATH:PICTURE_PATH+260] = path.ljust(260, b'\0')
        asked = struct.unpack_from('<I', self.memory, PICTURES)[0]+1
        struct.pack_into('<I', self.memory, PICTURES, asked)
        end = time.monotonic()+timeout
        while self.state()['pictures'] != asked:
            if time.monotonic() > end:
                raise TimeoutError('The session handed in no frame for the picture')
            time.sleep(.01)
        if result := self.state()['picture_result']:
            raise RuntimeError(f'Picture failed: {result:#x}')
        files = []
        for eye in (0, 1):
            raw = pathlib.Path(f'{stem}.{eye}')
            data = raw.read_bytes()
            raw.unlink()
            if eye not in eyes:
                continue
            _, width, height, _ = struct.unpack_from('<4I', data)
            files.append(stem.with_name(f'{stem.name}-{eye}.png'))
            save_png(files[-1], width, height, memoryview(data)[16:], shrink)
        return files


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('state')
    press = commands.add_parser('press')
    press.add_argument('controls', nargs='+')
    press.add_argument('--hold', type=float, default=.12)
    stick = commands.add_parser('stick')
    stick.add_argument('hand', choices=('l', 'r'))
    stick.add_argument('x', type=float)
    stick.add_argument('y', type=float)
    stick.add_argument('--hold', type=float, default=.15)
    head = commands.add_parser('head')
    head.add_argument('--yaw', type=float, default=0)
    head.add_argument('--pitch', type=float, default=0)
    head.add_argument('--height', type=float, default=1.7)
    picture = commands.add_parser('picture')
    picture.add_argument('name')
    picture.add_argument('--shrink', type=int, default=1, help='keep every so many pixels a side')
    picture.add_argument('--left', action='store_true', help='the left eye only')
    commands.add_parser('rest')
    args = parser.parse_args()
    headset = Headset()
    if args.command == 'press':
        headset.press(*args.controls, hold=args.hold)
    elif args.command == 'stick':
        headset.push({'l': LEFT, 'r': RIGHT}[args.hand], args.x, args.y, hold=args.hold)
    elif args.command == 'head':
        headset.head((0, args.height, 0), yaw=args.yaw, pitch=args.pitch)
    elif args.command == 'picture':
        for file in headset.picture(OUTPUT/args.name, shrink=args.shrink, eyes=(0,) if args.left else (0, 1)):
            print(file)
        return
    elif args.command == 'rest':
        headset.rest()
    print(json.dumps(headset.state(), indent=2))


if __name__ == '__main__':
    main()
