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
MAGIC, VERSION = 0x48535053, 3
INPUT_BYTES, OUTPUT_BYTES = 440, 240
HEAD, HANDS, HAND_BYTES, BUTTONS = 24, 52, 52, 156
FOCUSED, RECENTERS, PICTURES, PICTURE_PATH, PICTURE_SHRINK = 160, 164, 168, 172, 432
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


def save_png(path, width, height, rgba):
    """RGBA rows as an opaque PNG (no imaging package: a clone has none)."""
    rows = []
    for y in range(height):
        line = rgba[y*width*4:(y+1)*width*4]
        rgb = bytearray(width*3)
        for c in range(3):
            rgb[c::3] = line[c::4]
        rows.append(b'\0'+bytes(rgb))

    def chunk(name, payload):
        return struct.pack('>I', len(payload))+name+payload+struct.pack('>I', zlib.crc32(name+payload))
    size = struct.pack('>2I5B', width, height, 8, 2, 0, 0, 0)
    pathlib.Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR', size) +
                                   chunk(b'IDAT', zlib.compress(b''.join(rows), 3))+chunk(b'IEND', b''))


def turned(q):
    """The three columns of a quaternion's rotation."""
    x, y, z, w = q
    return ((1-2*(y*y+z*z), 2*(x*y+w*z), 2*(x*z-w*y)),
            (2*(x*y-w*z), 1-2*(x*x+z*z), 2*(y*z+w*x)),
            (2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y)))


def lay_over(eye, width, height, view, layer, layer_width, layer_height, quad):
    """Lays a layer over an eye's RGBA picture as a headset does: in linear light, the layer's colour already
    multiplied by its cover."""
    linear = [c/255/12.92 if c < 11 else ((c/255+.055)/1.055)**2.4 for c in range(256)]
    shown = bytes(round(255*(v*12.92 if v < .0031308 else 1.055*v**(1/2.4)-.055)) for v in (n/8191 for n in range(8192)))
    axes = turned(quad['orientation'])

    def inside(v):
        """A direction as the layer's own axes see it."""
        return [sum(a*b for a, b in zip(axis, v)) for axis in axes]
    right, up, back = map(inside, turned(view['orientation']))
    ox, oy, oz = inside([a-b for a, b in zip(view['position'], quad['position'])])
    left, right_edge, top, bottom = map(math.tan, view['fov'])
    across, down = layer_width/quad['size'][0], layer_height/quad['size'][1]
    for py in range(height):
        ty = top+(py+.5)/height*(bottom-top)
        bx, by, bz = (u*ty-b for u, b in zip(up, back))
        for px in range(width):
            tx = left+(px+.5)/width*(right_edge-left)
            dz = bz+right[2]*tx
            if dz >= -1e-6:
                continue
            t = -oz/dz
            x = (ox+t*(bx+right[0]*tx))*across+layer_width/2-.5
            y = layer_height/2-.5-(oy+t*(by+right[1]*tx))*down
            if t <= 0 or not (0 <= x < layer_width-1 and 0 <= y < layer_height-1):
                continue
            at = (int(y)*layer_width+int(x))*4
            under = at+layer_width*4
            if not (layer[at+3] or layer[at+7] or layer[under+3] or layer[under+7]):
                continue
            fx, fy = x % 1, y % 1
            parts = ((at, (1-fx)*(1-fy)), (at+4, fx*(1-fy)), (under, (1-fx)*fy), (under+4, fx*fy))
            clear = 1-sum(layer[p+3]*w for p, w in parts)/255
            to = (py*width+px)*4
            for c in range(3):
                value = linear[eye[to+c]]*clear+sum(linear[layer[p+c]]*w for p, w in parts)
                eye[to+c] = shown[min(8191, int(value*8191+.5))]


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
        right, right_fov = struct.unpack_from('<7f', raw, 148), struct.unpack_from('<4f', raw, 176)
        hud = struct.unpack_from('<9f', raw, 192)
        taken = struct.unpack_from('<I', raw, 228)[0]
        return dict(session=bool(sessions), state=STATES.get(state, state), frames=frames, submitted=submitted, late=late,
                    shows=[name for bit, name in LAYERS.items() if layers & bit], pictures=done, pictures_taken=taken,
                    picture_result=result,
                    haptics=haptics[:2], haptic_strength=haptics[2:4], haptic_seconds=haptics[4:6],
                    left_view=dict(position=view[:3], orientation=view[3:]), fov=fov,
                    right_view=dict(position=right[:3], orientation=right[3:]), right_fov=right_fov,
                    screen=dict(position=screen[:3], orientation=screen[3:7], size=screen[7:]),
                    hud=dict(position=hud[:3], orientation=hud[3:7], size=hud[7:]))

    def shows(self):
        return self.state()['shows']

    def take(self, stem, shrink=1, timeout=5):
        """Copies the next frame handed in, without holding the session up, and returns what `develop` makes PNG
        files of. Each pixel is the mean of `shrink` a side."""
        stem = pathlib.Path(stem).resolve()
        stem.parent.mkdir(parents=True, exist_ok=True)
        path = str(stem).encode()
        if len(path) > 255:
            raise ValueError(f'Picture path too long: {stem}')
        self.memory[PICTURE_PATH:PICTURE_PATH+260] = path.ljust(260, b'\0')
        struct.pack_into('<I', self.memory, PICTURE_SHRINK, shrink)
        asked = struct.unpack_from('<I', self.memory, PICTURES)[0]+1
        struct.pack_into('<I', self.memory, PICTURES, asked)
        self._until('pictures_taken', asked, timeout)
        return dict(self.state(), asked=asked, stem=stem)

    def _until(self, counter, value, timeout):
        end = time.monotonic()+timeout
        while (self.state()[counter]-value) % (1 << 32) >= 1 << 31:
            if time.monotonic() > end:
                raise TimeoutError('The session handed in no frame for the picture')
            time.sleep(.002)

    def develop(self, taken, eyes=(0, 1), hud=True, timeout=10):
        """The `eyes`' images of a picture taken, as PNG files `stem`-0.png and -1.png. A HUD on a layer of its own
        (STEADY HUD) lies over them, unless not `hud`."""
        self._until('pictures', taken['asked'], timeout)
        if result := self.state()['picture_result']:
            raise RuntimeError(f'Picture failed: {result:#x}')
        stem, images, files = taken['stem'], {}, []
        for image in (0, 1, 2):
            raw = pathlib.Path(f'{stem}.{image}')
            if raw.exists():
                data = bytearray(raw.read_bytes())
                raw.unlink()
                images[image] = (memoryview(data)[16:], *struct.unpack_from('<4I', data)[1:3])
        for eye in eyes:
            image, width, height = images[eye]
            if hud and 2 in images:
                side = 'right' if eye else 'left'
                view = dict(taken[side+'_view'], fov=taken['right_fov' if eye else 'fov'])
                lay_over(image, width, height, view, *images[2], taken['hud'])
            files.append(stem.with_name(f'{stem.name}-{eye}.png'))
            save_png(files[-1], width, height, image)
        return files

    def picture(self, stem, timeout=5, shrink=1, eyes=(0, 1), hud=True):
        """The next frame handed in, as `develop`'s PNG files."""
        return self.develop(self.take(stem, shrink, timeout), eyes, hud)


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
    picture.add_argument('--shrink', type=int, default=1, help='make one of every so many pixels a side')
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
