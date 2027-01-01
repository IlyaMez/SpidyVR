"""The city ahead of the player: which tiles are loaded, and how their buildings take the place of the far ones' cards.

Runs beside a VR session, one on the simulated headset for instance, and only reads the game but for the distance it
asks Spidy for (native_city.hpp):

    python tools/run_game_vr.py --auto-launch --xr-runtime build/windows-ninja/spidy_sim_headset.json --stop-after 300
    python tools/probe_city.py state                   the game's own distances, the tiles and cards round the player
    python tools/probe_city.py watch --seconds 20      each tile as it loads, and each building as it fades in or pops
    python tools/probe_city.py ahead 250 --at-once     how far out the tiles load (0: the game's own 150 m)
    python tools/probe_city.py compare 0 200 250 300   each in turn where the player stands: tiles, memory, frames,
                                                       and a picture (reports/city-probe)

A card ("impostor") is what the game draws of a building it has not loaded, or that is beyond its impostor distance.
`watch` calls a change to the building a fade when the card dissolved over at least a tenth of a second, and a pop when
it did not.
"""
import argparse
import ctypes as c
import json
import math
import pathlib
import struct
import sys
import time
from bridge_game import ROOT, prepare
from capture_game_state import Game, find_game, open_process, close
from observe_game import call_remote
from run_game_vr import city_snapshot, pace_snapshot, stream_snapshot, timing_snapshot

DLL = ROOT/'build/windows-ninja/spidy_stereo_probe.dll'
OUTPUT = ROOT/'reports/city-probe'
SCENES, STREAMING = 0x7c37560, 0xe2050  # the scene manager and its streaming part
TILES, TILE_COUNT, TILE_BYTES, PLAYER, ASKED, ASKED_COUNT = 0x60, 0x68, 0x60, 0xfc0, 0xfd0, 0xfd8
# A tile's states as the game goes through them.
STATES = {0: 'out', 1: 'wanted', 2: 'loading', 3: 'loading', 4: 'loaded', 5: 'there', 6: 'leaving'}
# The cards are model instances like any other, in the scene's table of handles (16 bytes each: the instance, its
# generation, its number). A card has one or both of the models it stands for (+e0, +e8), and the building's zone, by
# its number in a table of its own (+a8; 24 bytes each: how many wait for it at +8, the zone at +e).
CARDS, CARD_COUNT, ZONES, ZONE_RECORDS, ZONE_BYTES = 0x7a436e8, 0x7a43704, 0x7a435b0, 0x621d940, 0x621d948
FRAME = 0x7a7fbf8
SETTINGS = {
    0x7a2ef20: ('frame rate mode (0: 60, 1: 30, 2: 75, 3: 120, 4: 144, 5: 240)', 'i'),
    0x7a89168: ('ImpostorDrawDistanceRuntimeEnvProbe', 'f'), 0x7a8916c: ('ImpostorHQBaseDistance', 'f'),
    0x7a89170: ('ImpostorDrawDistance', 'f'), 0x7a89174: ('ImpostorDrawDistance60Hz', 'f'),
    0x7a89178: ('DefaultHFov', 'f'),
    0x7a8917c: ('HibernateInstLongDrawDistance', 'f'), 0x7a89180: ('HibernateInstLongDrawDistance60Hz', 'f'),
    0x7a89184: ('HibernateInstDrawDistance', 'f'), 0x7a89188: ('HibernateInstDrawDistance60Hz', 'f'),
    0x7a8918c: ('HibernateInstOffScrDrawDistance', 'f'), 0x7a89190: ('HibernateInstOffScrDrawDistance60Hz', 'f'),
    0x7a89194: ('HibernateFXDrawDistance', 'f'), 0x7a89198: ('HibernateFXDrawDistance60Hz', 'f'),
    0x7a8919c: ('HibernateATestFadeDistance', 'f'), 0x7a891a0: ('HibernateATestFadeDistance60Hz', 'f'),
    0x7a891a4: ('HibernateInstRadiusFactor', 'f'), 0x7a891a8: ('HibernateInstRadiusFactor60Hz', 'f'),
    0x609d758: ('Level of Detail', 'f'),
    0x621da20: ('zone loading a frame, least', 'f'), 0x621da24: ('zone loading a frame, most', 'f'),
    0x621da28: ('zone loading urgency', 'f'),
    0x7c8c16c: ('urgent within', 'f'), 0x7c8c170: ('not urgent beyond', 'f'),
}


class City:
    def __init__(self, pid=None):
        self.game = Game(pid or find_game())
        self.process = open_process(0x0400 | 0x0010 | 0x0020 | 0x0008 | 0x0002, False, self.game.pid)
        if not self.process:
            raise c.WinError(c.get_last_error())
        self.dll, self.digest = prepare(self.game.pid, self.process, DLL, ROOT/'reports/stereo-modules',
                                        ('SpidyCityData', 'SpidyCityAhead', 'SpidyPaceData', 'SpidyStreamData',
                                         'SpidyXrTimingData', 'SpidyImpostorReach'))
        self.every = None  # the city's cards: they stay as long as the level does

    def close(self):
        close(self.process)
        self.game.close()

    def number(self, rva, kind='i'):
        raw = self.game.read(self.game.base+rva, 4)
        return struct.unpack('<'+kind, raw)[0] if len(raw) == 4 else None

    def settings(self):
        return {name: round(value, 4) if isinstance(value := self.number(rva, kind), float) else value
                for rva, (name, kind) in SETTINGS.items()}

    def ahead(self, metres, at_once=False, game_fades=False):
        code = call_remote(self.process, self.dll['SpidyCityAhead'],
                           metres | (0x10000 if at_once else 0) | (0x20000 if game_fades else 0))
        if code:
            raise RuntimeError(f'Refused: {code}')

    def city(self):
        return city_snapshot(self.game, self.dll['SpidyCityData'])

    def pace(self):
        return pace_snapshot(self.game, self.dll['SpidyPaceData'])

    def stream(self):
        return stream_snapshot(self.game, self.dll['SpidyStreamData'])

    def manager(self):
        scenes = self.game.pointer(self.game.base+SCENES)
        return self.game.pointer(scenes+STREAMING) if scenes else 0

    def player(self):
        raw = self.game.read(self.manager()+PLAYER, 12)
        return struct.unpack('<3f', raw) if len(raw) == 12 else None

    def tiles(self, within=None):
        """Every tile (or those whose middle is within so many metres), nearest first."""
        at = self.manager()
        table = self.game.pointer(at+TILES)
        count = struct.unpack('<i', self.game.read(at+TILE_COUNT, 4))[0]
        player = self.player()
        if not table or not 0 < count <= 0x800 or not player:
            return []
        raw = self.game.read(table, count*TILE_BYTES)
        found = []
        for i in range(len(raw)//TILE_BYTES):
            x, y, z, load, unload = struct.unpack_from('<5f', raw, i*TILE_BYTES+0x10)
            off = math.hypot(x-player[0], z-player[2])
            if within is None or off <= within:
                state = raw[i*TILE_BYTES+0x5b]
                found.append(dict(index=i, middle=(round(x), round(y), round(z)), off=round(off, 1), load=load,
                                  unload=unload, state=state, name=STATES.get(state, state)))
        return sorted(found, key=lambda t: t['off'])

    def loaded(self, zone):
        """Whether the zone a card's building is in has loaded, as the game asks (190cb20)."""
        if zone == 0xffff:
            return False
        table = self.game.pointer(self.game.base+ZONES)
        raw = self.game.read(table+zone*24+8, 8)
        if len(raw) != 8 or not struct.unpack_from('<I', raw)[0]:
            return False
        number = struct.unpack_from('<h', raw, 6)[0]
        if number < 0:
            return True
        size = struct.unpack('<Q', self.game.read(self.game.base+ZONE_BYTES, 8))[0]
        record = self.game.pointer(self.game.base+ZONE_RECORDS)+number*size
        flags, wait = self.game.read(record+0x2ba, 1), self.game.read(record+0x1b8, 4)
        return bool(flags and flags[0] & 1 and struct.unpack('<i', wait)[0] <= 0)

    def all_cards(self):
        """Every card of the level: its address, place and size."""
        table, count = self.game.pointer(self.game.base+CARDS), self.number(CARD_COUNT)
        if not table or not 0 < count < 1 << 20:
            return []
        raw, end = self.game.read(table, count*16), table+count*16
        # A free entry is a link in the table itself. The rest lie close together: read in long runs.
        at = sorted({p for i in range(len(raw)//16)
                     if (p := struct.unpack_from('<Q', raw, i*16)[0]) >= 0x10000 and not table <= p < end})
        found, run = [], []
        for p in at+[None]:
            if run and (p is None or p-run[-1] > 0x10000):
                data = self.game.read(run[0], run[-1]-run[0]+0x100)
                for q in run:
                    o = q-run[0]
                    if len(data) < o+0xf0 or not any(data[o+0xe0:o+0xf0]) or data[o+0xac] > 24 or data[o+0xad] > 24:
                        continue
                    # Its own id and its tile's, and its facade's scale: other instances are shorter, and have the
                    # next one's bytes here.
                    ident, tile = struct.unpack_from('<2Q', data, o+0xc8)
                    if not ident >> 63 or not tile or not 0 < struct.unpack_from('<f', data, o+0xb0)[0] <= 100:
                        continue
                    middle, half = struct.unpack_from('<3f', data, o+0x30), struct.unpack_from('<3f', data, o+0x70)
                    zone, facade = struct.unpack_from('<H', data, o+0xa8)[0], struct.unpack_from('<H', data, o+0x9c)[0]
                    flags, handle = struct.unpack_from('<I', data, o+0xa0)[0], struct.unpack_from('<I', data, o+0x64)[0]
                    number = handle & 0xffffff
                    # As the job that draws them has it (16f8db4..16f8e08): its own handle's, and not switched off.
                    if number < count and struct.unpack_from('<Q', raw, number*16)[0] == q and not flags >> 9 & 1 \
                            and zone != 0xffff:
                        found.append(dict(card=q, middle=middle, half=half, zone=zone, facade=facade))
                run = []
            if p is not None:
                run.append(p)
        return found

    def cards(self, within):
        """The buildings' cards whose middle is within so many metres of the player, nearest first."""
        if self.every is None:
            self.every = self.all_cards()
        player = self.player()
        near = [dict(k, off=round(off, 1)) for k in self.every
                if (off := math.hypot(k['middle'][0]-player[0], k['middle'][2]-player[2])) <= within]
        return sorted(near, key=lambda t: t['off'])

    def fade(self, card):
        """A card's fade: where it goes and where it is (0 the card, 24 the building), and its zone's number."""
        raw = self.game.read(card+0xa8, 6)
        return (raw[4], raw[5], struct.unpack_from('<H', raw)[0]) if len(raw) == 6 else None

    def watch(self, seconds, within=400, say=print, on_event=None):
        """What loads and what changes in `seconds`, as a list of events."""
        began = time.perf_counter()
        tiles, cards, events = {}, {}, []
        looked = -1e9
        near = []
        first = True

        def event(**what):
            events.append(what)
            if say:
                say(json.dumps(what))
            if on_event:
                on_event(what)

        def place(k):
            at = self.player()
            return dict(building=[round(v) for v in k['middle']], half=[round(v) for v in k['half']],
                        off=round(math.hypot(k['middle'][0]-at[0], k['middle'][2]-at[2]), 1))
        while (now := time.perf_counter()-began) < seconds:
            if now-looked > 1.5:
                near = self.cards(within)
                looked = now
            for t in self.tiles(within+100):
                was = tiles.get(t['index'])
                if was and was[0] != t['state']:
                    since = now-was[1]
                    if t['state'] in (1, 5, 6, 0):
                        event(t=round(now, 2), tile=t['middle'], state=t['name'], off=t['off'],
                              after=round(since, 2))
                if not was or was[0] != t['state']:
                    # The time a tile was first wanted is kept until it is there.
                    keep = was[1] if was and was[0] in (1, 2, 3, 4) and t['state'] in (2, 3, 4) else now
                    tiles[t['index']] = (t['state'], keep)
            for k in near:
                state = self.fade(k['card'])
                if not state:
                    continue
                to, at, zone = state
                loaded = self.loaded(zone)
                was = cards.get(k['card'])
                if was is None:
                    cards[k['card']] = dict(loaded=loaded, to=to, at=at, begun=None)
                    continue
                if to != at and was['to'] == was['at']:
                    was['begun'] = (now, at)
                if to == at and was['begun']:
                    event(t=round(now, 2), **place(k), change='fade', to=to,
                          seconds=round(now-was['begun'][0], 2))
                    was['begun'] = None
                elif to == at and was['at'] != at and not was['begun']:
                    event(t=round(now, 2), **place(k), change='pop', was=was['at'], to=to)
                if loaded != was['loaded'] and not first:
                    event(t=round(now, 2), **place(k), change='loaded' if loaded else 'unloaded', to=to, now=at)
                was.update(loaded=loaded, to=to, at=at)
            first = False
        return events


def rates(city, seconds):
    """The frames of `seconds`: a second, and the share of them that waited for the headset, and for how long."""
    a, began = city.pace(), time.perf_counter()
    time.sleep(seconds)
    b, passed = city.pace(), time.perf_counter()-began
    frames, waits = b['frames']-a['frames'], b['waits']-a['waits']
    waited = (b['waits']*(b['wait_mean_ms'] or 0)-a['waits']*(a['wait_mean_ms'] or 0))
    return dict(frames_a_second=round(frames/passed, 1), waited=round(waits/frames, 3) if frames else None,
                spare=round(waited/1000/passed, 3))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = p.add_subparsers(dest='command', required=True)
    state = commands.add_parser('state')
    state.add_argument('--within', type=float, default=200, help='metres round the player')
    watch = commands.add_parser('watch')
    watch.add_argument('--seconds', type=float, default=20)
    watch.add_argument('--within', type=float, default=400)
    ahead = commands.add_parser('ahead')
    ahead.add_argument('metres', type=int)
    ahead.add_argument('--at-once', action='store_true', help='whatever the frames do')
    ahead.add_argument('--game-fades', action='store_true')
    compare = commands.add_parser('compare')
    compare.add_argument('metres', type=int, nargs='+')
    compare.add_argument('--settle', type=float, default=6, help='seconds each is given to load')
    compare.add_argument('--name', default='compare')
    a = p.parse_args()
    city = City()
    try:
        if a.command == 'state':
            print(json.dumps(dict(settings=city.settings(), player=city.player(), city=city.city(),
                                  pace=city.pace(), stream=city.stream()), indent=1))
            for t in city.tiles(a.within+150):
                print(json.dumps(t))
            cards = city.cards(a.within)
            print(len(cards), 'cards;', sum(1 for k in cards if k['facade']), 'with a facade layer')
            for k in cards[:60]:
                to, now, zone = city.fade(k['card'])
                print(json.dumps(dict(k, card=hex(k['card']), to=to, now=now, loaded=city.loaded(zone),
                                      middle=[round(v, 1) for v in k['middle']], half=[round(v, 1) for v in k['half']])))
        elif a.command == 'watch':
            events = city.watch(a.seconds, a.within)
            fades = [e for e in events if e.get('change') == 'fade']
            print(json.dumps(dict(fades=len(fades), pops=sum(e.get('change') == 'pop' for e in events),
                                  fade_seconds=round(sum(e['seconds'] for e in fades)/len(fades), 2) if fades else None,
                                  city=city.city())))
        elif a.command == 'ahead':
            city.ahead(a.metres, a.at_once, a.game_fades)
            time.sleep(.5)
            print(json.dumps(city.city()))
        elif a.command == 'compare':
            from sim_headset import Headset
            headset, rows = Headset(), []
            OUTPUT.mkdir(parents=True, exist_ok=True)
            for metres in a.metres:
                city.ahead(metres, at_once=True)
                time.sleep(a.settle)
                rate, now, stream = rates(city, 3), city.city(), city.stream()
                files = headset.picture(OUTPUT/f'{a.name}-{metres}', eyes=(0,))
                rows.append(dict(metres=metres, load_m=now['load_m'], there=now['there'], asked=now['asked'], **rate,
                                 slots=stream['pool_used'], video_mb=stream['video_usage_mb'],
                                 texture_budget_mb=stream['texture_budget_mb'], picture=str(files[0])))
                print(json.dumps(rows[-1]), flush=True)
            (OUTPUT/f'{a.name}.json').write_text(json.dumps(rows, indent=1))
    finally:
        city.close()
    return 0


if __name__ == '__main__':
    sys.exit(main())
