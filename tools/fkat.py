#!/usr/bin/env python3
"""FKAT: what became of each picture of a title, and which were torn, from the marks that the host draws into them (protocol/fkat.h).

    fkat.py [APP] [--host FILE] [--page FILE] [--list]

APP:    what the app wrote with --fkat FILE (session/fkatFile.h says what is in it).
--host: the host's own lines about the same pictures: of Kyty the file <title>.fkat.txt beside the title's log (KYTY_FKAT=1). With it is told where a missing picture went, and what
        the host's own screen got. It alone is enough for the latter.
--page: one HTML page with a time line that can be zoomed. It needs nothing from the network.
--list: a line for each picture that was shown, in that order: when, how long, the title's own (R) or a generated one (G), which, and where it is torn.

Nothing but Python's own library is needed.
"""
import argparse
import bisect
import json
import statistics
import sys

BAR_FROM, BAR_TO, BAR_US, BAR_WIDE = 3.0, 45.0, 1400000, 2.0  # protocol/fkat.h
EDGE_COUNT = 32  # as far as the bar at the edge counts
STILL = 0.25  # s; a longer gap is a load or a pause, and no picture is late by it


def bar_at(at_us):
    return BAR_FROM + (BAR_TO - BAR_FROM) * (at_us % (1 << 32) % BAR_US) / BAR_US


class Picture:
    """One that was put up."""

    def __init__(self, made, frame, before, phase, shown, at):
        self.made, self.frame, self.before, self.phase, self.shown, self.at = made, frame, before, phase, shown, at  # at: s, the host's clock

    def content(self):
        """The moment of the title that it stands for, counted in the title's frames."""
        return self.frame - self.before * (1 - self.phase) if self.made else self.frame

    def name(self):
        return 'G %d..%d at %.2f' % (self.frame - self.before, self.frame, self.phase) if self.made else 'R %d' % self.frame


class Seen:
    """One that the app showed."""

    def __init__(self, words):
        self.number, self.host_number = int(words[0]), int(words[1])
        self.sent, self.whole, self.taken, self.shown = (int(w) / 1e6 for w in words[2:6])
        self.missing, self.apart, self.trip = int(words[6]), int(words[7]) / 1e6, int(words[8]) / 1e6
        self.size, self.codec, self.colour, self.bytes = words[9] + 'x' + words[10], words[11], words[12], int(words[13])
        self.seen = None  # by the screen
        self.never = False
        self.said = 'nothing'  # of the strip: mark, none, broken
        self.picture = None
        self.bar = self.wide = self.worst = None
        self.phase_seen = self.blend = None
        self.beyond = False  # of what the host's file ends before
        self.edge = 'nothing'  # what the bar at the left edge said: whole, torn, unread, none
        self.parts = []  # of a torn one, from the top: (from this part of the height on, generated, the low bits of its count)
        self.tears = []  # (height, what is above, what is below)

    def torn(self):
        return 'TORN: %s, %s' % (self.tears[0][1], ', '.join('from %.0f %% down %s' % (at * 100, below) for at, _, below in self.tears)) if self.tears else ''


def read_app(path):
    pictures, agreed, latest = [], [], {}
    with open(path, encoding='utf-8', errors='replace') as file:
        if file.readline().split() != ['kytylink', 'fkat', '1']:
            sys.exit('%s: this is not what an app writes with --fkat' % path)
        for line in file:
            words = line.split()
            try:
                if words[0] == 'picture':
                    one = Seen(words[1:])
                    pictures.append(one)
                    latest[one.number] = one  # (a new connection counts from the start)
                elif words[0] == 'agreed':
                    agreed.append((int(words[1]) / 1e6, words[2] + 'x' + words[3], int(words[4]) / 1000))
                elif words[0] == 'seen' and int(words[1]) in latest:
                    latest[int(words[1])].seen = int(words[2]) / 1e6 or None
                    latest[int(words[1])].never = int(words[2]) == 0
                elif words[0] == 'mark' and int(words[1]) in latest:
                    one = latest[int(words[1])]
                    one.said = {'real': 'mark', 'made': 'mark'}.get(words[2], words[2])
                    if one.said == 'mark':
                        one.picture = Picture(words[2] == 'made', int(words[3]), int(words[4]), int(words[5]) / 256, int(words[6]), int(words[7]))
                    if words[8] != '-':
                        one.bar, one.wide = float(words[8]), float(words[9])
                    if words[10] != '-':
                        one.worst = float(words[10])
                elif words[0] == 'edge' and int(words[1]) in latest:
                    parts = [part.split(':') for part in words[4:]]
                    one = latest[int(words[1])]
                    one.parts = [(int(at) / 1000, what == 'made', int(count)) for at, what, count in parts]
                    one.edge = words[2]
            except (IndexError, ValueError):
                continue  # the last line of a run that ended badly
    return pictures, agreed


class Host:
    def __init__(self):
        self.put_up = {}    # ID: (s, Picture), in the order in which they were drawn
        self.shown = []     # (s, ID): handed to the display, or, where that is known, when the GPU had done it, if later
        self.stream = {}    # ID: (s, NUMBER, what)
        self.number = {}    # NUMBER: ID
        self.coded = {}     # NUMBER: (s, bytes, ready, waited ms, coding ms)
        self.not_sent = {}  # NUMBER: (s, why)
        self.rates = []     # (s, pictures a second)


def read_host(path):
    host = Host()
    with open(path, encoding='utf-8', errors='replace') as file:
        for line in file:
            words = line.split()
            try:
                kind, at = words[0], float(words[1])
                if kind == 'N':
                    host.put_up[int(words[2])] = (at, Picture(words[3] == 'made', int(words[4]), int(words[5]), float(words[6]), int(words[7]), float(words[8])))
                elif kind == 'V':
                    host.shown.append((at, int(words[2])))
                elif kind == 'D' and host.shown and at - host.shown[-1][0] < 0.03 and host.put_up[host.shown[-1][1]][1].made:
                    host.shown[-1] = (max(at, host.shown[-1][0]), host.shown[-1][1])  # (2x: the generated picture, handed over before the GPU has made it)
                elif kind == 'S':
                    number, what = int(words[3]), words[4]
                    if what == 'taken' or int(words[2]) not in host.stream:  # (one that was left out may be asked for again)
                        host.stream[int(words[2])] = (at, number, what)
                    if number:
                        host.number[number] = int(words[2])
                elif kind == 'K':
                    host.coded[int(words[2])] = (at, int(words[3]), float(words[4]), float(words[5]), float(words[6]))
                elif kind == 'X':
                    host.not_sent[int(words[2])] = (at, words[3])
                elif kind == 'H':
                    host.rates.append((at, int(words[2]) / 1000))
            except (IndexError, ValueError):
                continue
    if not host.put_up:
        sys.exit('%s: no picture was marked: is KYTY_FKAT=1 set, and is this the right file?' % path)
    return host


# ---- What comes of it

def clocks(pictures):
    """The host's clock from the app's: for each picture by the shortest way there and back near it, which is right to within half of that way."""
    known = [p for p in pictures if p.trip > 0]
    if not known:
        return None
    best, step = {}, 10.0
    for p in known:
        key = int(p.shown / step)
        if key not in best or p.trip < best[key].trip:
            best[key] = p
    keys = sorted(best)

    def apart(at):
        i = bisect.bisect_left(keys, int(at / step))
        near = min(keys[max(i - 1, 0):i + 1], key=lambda k: abs(k - at / step))
        return best[near].apart
    apart.error = max(best[k].trip for k in keys) / 2
    return apart


def unfold(pictures, host_time, host):
    """The strip has only the low bits of the counts and of the time. All of them are in the host's lines; where these have nothing about a picture, the high ones are those of what came before.
    How many strips say something else than the host: a fault of this tool."""
    other = 0
    known = [host.put_up.get(host.number.get(p.host_number)) if host else None for p in pictures]
    last = max(host.number, default=0) if host else 0
    first = next((k[1] for k in known if k is not None), None)
    frame, shown = (first.frame, first.shown) if first is not None else (None, None)
    for p, is_known in zip(pictures, known):
        mark = p.picture
        if is_known is not None:
            by_host = is_known[1]
            if mark is not None and (mark.made, mark.frame % (1 << 18), mark.shown % 256) != (by_host.made, by_host.frame % (1 << 18), by_host.shown % 256):
                other += 1
            p.picture, frame, shown = by_host, by_host.frame, by_host.shown
            continue
        p.beyond = host is not None and p.host_number > last
        if mark is None:
            continue
        if frame is not None:
            mark.frame += round((frame - mark.frame) / (1 << 18)) * (1 << 18)
            mark.shown += round((shown - mark.shown) / 256) * 256
        frame, shown = mark.frame, mark.shown
        low = mark.at
        if host_time is not None:  # near the time at which it was shown
            now = round((p.shown - host_time(p.shown)) * 1e6)
            low += round((now - low) / (1 << 32)) * (1 << 32)
        mark.at = low / 1e6
    return other


def find_tears(pictures, host):
    """Which pictures the parts of a torn one are of: the bar has the low bits of their counts, and they are near it."""
    by_count = {p.shown: p for _, p in host.put_up.values()} if host else {}
    for p in pictures:
        if p.picture is not None:
            by_count.setdefault(p.picture.shown, p.picture)
    near = 0
    for p in pictures:
        near = p.picture.shown if p.picture is not None else near
        if p.edge != 'torn':
            continue
        names = []
        for _, made, count in p.parts:
            shown = near + (count - near + EDGE_COUNT // 2) % EDGE_COUNT - EDGE_COUNT // 2
            which = by_count.get(shown)
            names.append(which.name() if which is not None and which.made == made else '%s number %d' % ('G' if made else 'R', shown))
        p.tears = [(p.parts[i][0], names[i - 1], names[i]) for i in range(1, len(names))]


def frame_times(pictures, host):
    times = {p.frame: p.at for _, p in host.put_up.values() if not p.made} if host else {}
    for p in pictures:
        if p.picture is not None and not p.picture.made:
            times.setdefault(p.picture.frame, p.picture.at)
    return times


def phases(pictures, times):
    """Where the bar is in a generated picture, between where it was in its two neighbours: the moment that its content is of."""
    for p in pictures:
        mark = p.picture
        if mark is None or not mark.made or p.bar is None or p.said != 'mark':
            continue
        first, second = times.get(mark.frame - mark.before), times.get(mark.frame)
        if first is None or second is None:
            continue
        a, b = bar_at(round(first * 1e6)), bar_at(round(second * 1e6))
        if b - a < 0.3 or b - a > 4:  # it began anew between them, or stood nearly still, or the two are far apart
            continue
        p.phase_seen = (p.bar - a) / (b - a)
        p.blend = p.wide > BAR_WIDE + (b - a) * 0.6


class Row:
    """Pictures on a screen, one after the other: when each came, and which."""

    def __init__(self, name, items):  # (s, Picture or None)
        self.name, self.items = name, items
        self.gaps = [(b[0] - a[0], a[1]) for a, b in zip(items, items[1:]) if b[0] - a[0] < STILL]
        self.back, self.same, self.anew = [], [], 0
        self.crossed = 0  # in the right order, but numbered in another one: with frame generation the host can mark a picture before the one that goes ahead of it
        last = None
        for at, picture in items:
            if picture is None:
                continue
            if last is not None:
                if picture.shown == last.shown:
                    self.same.append((at, picture))
                elif picture.content() < last.content() - 0.02:
                    self.back.append((at, picture, last))
                elif picture.shown < last.shown:
                    self.crossed += 1
            last = picture

    def seconds(self):
        return sum(g for g, _ in self.gaps)

    def rate(self):
        return len(self.gaps) / self.seconds() if self.gaps else 0

    def of(self, made):
        return [g for g, p in self.gaps if p is not None and p.made == made]


def spread(values):
    if not values:
        return None
    values = sorted(values)
    at = lambda part: values[min(int(part * len(values)), len(values) - 1)]
    return {'n': len(values), 'p5': at(.05), 'p50': at(.5), 'p95': at(.95), 'p99': at(.99), 'most': values[-1], 'mean': statistics.fmean(values),
            'sd': statistics.pstdev(values)}


def in_ms(s):
    return 'none' if s is None else '%5.1f in the middle, 90 %% within %.1f to %.1f, 99 %% below %.1f, longest %.1f ms (%d)' % (
        s['p50'] * 1e3, s['p5'] * 1e3, s['p95'] * 1e3, s['p99'] * 1e3, s['most'] * 1e3, s['n'])


WHY = {
    'spare': 'spare: more than the agreed rate', 'left-out': 'left out: the network is busy, or no memory', 'nobody': 'no app', 'no-image': 'the coder has all images',
    'passed': 'passed over: the coder was behind', 'replaced': 'replaced before its time came', 'crowded': 'crowded: the next one took its turn, the title is uneven',
    'network': 'the next one took its turn, the network is busy', 'failed': 'could not be coded', 'no-room': 'no memory', 'gone': 'the app is gone',
    'way': 'sent, and never shown: lost, late, or a newer one was there', 'coding': 'taken, and nothing more is known', 'not asked': 'not offered to the stream'}


def missing(pictures, host, times_of_app):
    """Of all that was put up while the app was there: those that it did not show, and where they went."""
    if not pictures or times_of_app is None:
        return []
    shown = {host.number.get(p.host_number) for p in pictures}
    first, last = (p.shown - times_of_app(p.shown) for p in (pictures[0], pictures[-1]))
    lost, begun = [], False
    for ident, (at, picture) in host.put_up.items():
        if ident in shown:
            begun = True
            continue
        if not begun or at > last - 0.1 or at < first - 1:
            continue
        _, number, what = host.stream.get(ident, (at, 0, 'not asked'))
        if what == 'taken':
            what = host.not_sent[number][1] if number in host.not_sent else 'way' if number in host.coded else 'coding'
        lost.append((at, picture, what))
    return lost


def analyse(app_path, host_path):
    pictures, agreed = read_app(app_path) if app_path else ([], [])
    host = read_host(host_path) if host_path else None
    out = {'pictures': pictures, 'agreed': agreed, 'host': host, 'rows': [], 'lost': [], 'other': 0, 'gaps_in_count': None}
    apart = out['apart'] = clocks(pictures)
    out['other'] = unfold(pictures, apart, host)
    find_tears(pictures, host)
    if host:
        known = [(at, host.put_up[ident][1]) for at, ident in host.shown if ident in host.put_up]
        out['tv'] = Row("the host's display", known)
        out['rows'].append(out['tv'])
        out['lost'] = missing(pictures, host, apart)
        real = sorted(p.at for _, p in host.put_up.values() if not p.made)
        out['title'] = Row("the title's flips", [(at, None) for at in real])
    phases(pictures, frame_times(pictures, host))
    if pictures:
        on_screen = [p for p in pictures if not p.never]
        ours = (lambda p: p.seen) if sum(p.seen is not None for p in on_screen) > 0.9 * len(on_screen) else (lambda p: p.shown)
        out['by'] = 'when the screen began with them' if ours(on_screen[0]) != on_screen[0].shown or on_screen[0].seen else 'when they were handed to the screen'
        shift = apart if apart is not None else lambda at: 0.0
        items = [(ours(p) - shift(p.shown), p) for p in on_screen if ours(p) is not None]
        out['app_items'] = items
        out['app'] = Row("the app's screen", [(at, p.picture) for at, p in items])
        out['rows'].append(out['app'])
        times = frame_times(pictures, host)
        out['delay'], out['steady'] = [], []
        for at, p in items:
            mark = p.picture
            if mark is None or apart is None:
                continue
            first, second = times.get(mark.frame - mark.before), times.get(mark.frame)
            content = second if not mark.made else first + (second - first) * mark.phase if first is not None and second is not None else None
            if content is not None:
                out['steady'].append((at, at - content))
            if not mark.made:
                out['delay'].append(at - mark.at)
        if not host:
            numbers = [p.picture.shown for p in pictures if p.picture is not None]
            out['gaps_in_count'] = sum(max(b - a - 1, 0) for a, b in zip(numbers, numbers[1:]))
    return out


def verdict(a):
    lines = []
    say = lines.append
    if a['host']:
        title = a['title']
        say("The title: %.1f frames a second, one every %s" % (title.rate(), in_ms(spread([g for g, _ in title.gaps]))))
    for row in a['rows']:
        real, made = row.of(False), row.of(True)
        say('')
        say('On %s: %.1f pictures a second over %.0f s' % (row.name, row.rate(), row.seconds()))
        say("  a real one stays      %s" % in_ms(spread(real)))
        say("  a generated one stays %s" % in_ms(spread(made)))
        say('  order: %s; drawn or shown twice: %d%s' % ('right' if not row.back else '%d WRONG, first %s after %s' % (len(row.back), row.back[0][1].name(), row.back[0][2].name()), len(row.same),
                                                                  '' if not row.crossed else '; marked before one that goes ahead: %d' % row.crossed))
    if a['pictures']:
        pictures = a['pictures']
        read = sum(p.said == 'mark' for p in pictures)
        say('')
        say('The app showed %d pictures; %d strips were read (%.1f %%), %d broken, %d without one, %d not looked at' % (
            len(pictures), read, 100 * read / len(pictures), sum(p.said == 'broken' for p in pictures), sum(p.said == 'none' for p in pictures), sum(p.said == 'nothing' for p in pictures)))
        edges = {what: sum(p.edge == what for p in pictures) for what in ('whole', 'torn', 'unread', 'none')}
        looked = edges['whole'] + edges['torn']
        if looked + edges['unread']:
            say('  the bar at the left edge was read in %d (%.1f %%); in %d it is worn down or there only in part, in %d there is none' % (
                looked, 100 * looked / len(pictures), edges['unread'], edges['none']))
            torn = [(at, p) for at, p in a['app_items'] if p.tears]
            say('  torn: %s' % ('none' if not edges['torn'] else '%d of these (%.2f %%)' % (edges['torn'], 100 * edges['torn'] / looked)))
            tenths = [min(int(at * 10), 9) for _, p in torn for at, _, _ in p.tears]
            for tenth in sorted(set(tenths)):
                say('    %4d  between %d and %d %% of the height, from the top' % (tenths.count(tenth), tenth * 10, tenth * 10 + 10))
            for at, p in torn[:10]:
                say('    at %.4f s  %s' % (at - a['app_items'][0][0], p.torn()))
            if len(torn) > 10:
                say('    and %d more: --list' % (len(torn) - 10))
        if a['host']:
            say('  %d strips say something else than the host does%s' % (a['other'], '' if a['other'] == 0 else ': THIS TOOL IS WRONG'))
            beyond = sum(p.beyond for p in pictures)
            if beyond:
                say("  %d are from after the end of the host's file: only their strips say which they are" % beyond)
            put_up = len(a['lost']) + len({p.host_number for p in pictures if not p.beyond})
            say('  of %d that were put up meanwhile %d are missing (%.1f %%)' % (put_up, len(a['lost']), 100 * len(a['lost']) / max(put_up, 1)))
            for why in sorted({w for _, _, w in a['lost']}, key=lambda w: -sum(x[2] == w for x in a['lost'])):
                these = [p for _, p, w in a['lost'] if w == why]
                say('    %4d  %s (%d real, %d generated)' % (len(these), WHY.get(why, why), sum(not p.made for p in these), sum(p.made for p in these)))
        else:
            say('  %d of those that were put up are missing; the host\'s file (--host) says where they went' % a['gaps_in_count'])
        asked = [(p.picture.phase, p.phase_seen, p.blend) for p in pictures if p.phase_seen is not None]
        if asked:
            say('  phase of the generated ones: asked %.3f, seen %.3f on average; the difference: %.3f in the middle, 90 %% within %.3f to %.3f (%d)' % (
                statistics.fmean(x[0] for x in asked), statistics.fmean(x[1] for x in asked), spread([x[1] - x[0] for x in asked])['p50'],
                spread([x[1] - x[0] for x in asked])['p5'], spread([x[1] - x[0] for x in asked])['p95'], len(asked)))
            say('    %.1f %% have the bar twice or washed out, as two pictures laid over each other' % (100 * sum(x[2] for x in asked) / len(asked)))
        if a['delay']:
            say("  from the title's flip to the app's screen: %s" % in_ms(spread(a['delay'])))
            say('    the two clocks are compared by messages there and back, right to within %.2f ms' % (a['apart'].error * 1e3))
            say("  how evenly the motion runs: a picture's moment and when it is shown lie %.1f ms apart, give or take %.1f (standard deviation)" % (
                1e3 * spread([d for _, d in a['steady']])['mean'], 1e3 * spread([d for _, d in a['steady']])['sd']))
        if a['agreed']:
            say('  agreed: %s' % ', '.join('%s at %.0f a second' % (size, rate) for _, size, rate in a['agreed'][-6:]))
        if a['host'] and a['host'].rates:
            say('  the host said that the title makes: %s a second' % ', '.join('%.0f' % r for _, r in a['host'].rates[-8:]))
    return lines


BEYOND = ", after the end of the host's file"


def listed(a):
    row = a.get('app') or a.get('tv')
    begin = row.items[0][0]
    for i, (at, picture) in enumerate(row.items):
        stays = row.items[i + 1][0] - at if i + 1 < len(row.items) else 0
        app = a['app_items'][i][1] if 'app' in a else None
        yield '%10.4f s  %6.2f ms  %s%s%s' % (at - begin, stays * 1e3, picture.name() if picture else '?', BEYOND if app and app.beyond else '', '  ' + app.torn() if app and app.tears else '')


def page_data(a):
    starts = [row.items[0][0] for row in a['rows'] if row.items]
    begin = min(starts) if 'app' not in a else a['app'].items[0][0] - 1
    end = max(row.items[-1][0] for row in a['rows'] if row.items)
    r = lambda at: round((at - begin) * 1e3, 2)
    data = {'end': r(end), 'rows': [], 'lost': [], 'phase': [], 'delay': []}
    kind = lambda p: 2 if p is None else 1 if p.made else 0
    if a['host']:
        data['rows'].append({'name': "Host's display", 'items': [[r(at), kind(p), p.name(), p.shown] for at, p in a['tv'].items if at >= begin]})
    if 'app' in a:
        data['rows'].append({'name': "App's screen", 'items': [[r(at), kind(p.picture), (p.picture.name() if p.picture else p.said) + (BEYOND if p.beyond else ''), p.picture.shown if p.picture else 0] + ([p.torn()] if p.tears else [])
                                                                  for at, p in a['app_items']]})
        data['phase'] = [[r(at), round(p.picture.phase, 3), round(p.phase_seen, 3), int(p.blend)] for at, p in a['app_items'] if p.phase_seen is not None]
        data['delay'] = [[r(at), round(d * 1e3, 2)] for at, d in a['steady']]
    data['lost'] = [[r(at), kind(p), p.name(), WHY.get(why, why)] for at, p, why in a['lost']]
    return data


PAGE = r'''<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>FKAT</title><style>
:root{color-scheme:light dark;--ground:#fff;--ink:#191919;--soft:#666;--line:#e4e4e4;--real:#257de0;--made:#f47230;--none:#9a9a9a;--bad:#dc3c3d}
@media(prefers-color-scheme:dark){:root{--ground:#191919;--ink:#efefef;--soft:#9c9c9c;--line:#383838;--real:#338ced;--made:#e76624;--none:#7a7a7a}}
body{margin:0 auto;max-width:1200px;padding:24px 20px 60px;background:var(--ground);color:var(--ink);font:14px/1.5 system-ui,sans-serif}
h1{font-size:20px;margin:0 0 4px}h2{font-size:15px;margin:28px 0 2px}p{margin:2px 0;color:var(--soft)}
pre{white-space:pre-wrap;font:12.5px/1.55 ui-monospace,Consolas,monospace;border:1px solid var(--line);border-radius:6px;padding:12px 14px;margin:12px 0}
canvas{display:block;width:100%;touch-action:none;cursor:crosshair}
.bar{display:flex;gap:8px 18px;flex-wrap:wrap;align-items:center;margin:8px 0;color:var(--soft)}
button{font:inherit;color:var(--ink);background:none;border:1px solid var(--line);border-radius:5px;padding:3px 10px;cursor:pointer}
i{display:inline-block;width:11px;height:11px;border-radius:2px;margin-right:6px;vertical-align:-1px}
#tip{position:fixed;pointer-events:none;display:none;background:var(--ground);border:1px solid var(--line);border-radius:5px;padding:6px 9px;box-shadow:0 2px 10px #0003;font-size:12.5px;max-width:340px;z-index:2}
table{border-collapse:collapse;font-variant-numeric:tabular-nums}td,th{text-align:left;padding:3px 16px 3px 0;border-bottom:1px solid var(--line);font-weight:400}th{color:var(--soft)}
</style></head><body>
<h1>FKAT</h1><p>@SUB@</p><pre>@VERDICT@</pre>
<div class="bar"><button id="all">All</button><button data-s="5">5 s</button><button data-s="1">1 s</button><button data-s="0.2">0.2 s</button><span>Wheel: zoom. Drag: move. Times in s.</span></div>
<div class="bar"><span><i style="background:var(--real)"></i>the title's own picture</span><span><i style="background:var(--made)"></i>generated</span><span><i style="background:var(--none)"></i>strip not read</span><span><i style="background:var(--bad)"></i>&#x2715; put up, not shown by the app; a red line under a picture: torn</span></div>
<h2>Which picture is on the screen, and how long</h2><p>When many are beside each other the title's own are the upper half and the generated ones the lower. With 0.5 s or less in view a line leads from each picture on the host's display to the same one at the app.</p><canvas id="lanes"></canvas>
<h2>How long each picture stays, ms</h2><p id="gapname"></p><canvas id="gaps"></canvas>
<div id="phasebox"><h2>Phase of the generated pictures: seen less asked</h2><p>0: the content is of the moment that was asked for. Hollow: the bar is there twice or washed out.</p><canvas id="phase"></canvas></div>
<div id="delaybox"><h2>From a picture's moment in the title to the app's screen, ms</h2><p>A straight line is even motion.</p><canvas id="delay"></canvas></div>
<div id="tornbox"><h2>Torn pictures</h2><div id="torn"></div></div>
<h2>Pictures that the app did not show</h2><div id="lost"></div>
<div id="tip"></div><script>
const D=@DATA@;
const css=n=>getComputedStyle(document.documentElement).getPropertyValue(n).trim();
const $=id=>document.getElementById(id),tip=$('tip');let from=0,to=D.end;const L=112,R=10;
const colour=k=>css(['--real','--made','--none'][k]);
const stays=rows=>rows.forEach(r=>r.items.forEach((x,i)=>x.stay=i+1<r.items.length?r.items[i+1][0]-x[0]:0));stays(D.rows);
const app=D.rows[D.rows.length-1];$('gapname').textContent="On: "+app.name.toLowerCase()+". Longer than 60 ms is drawn at the edge.";
const X=(c,t)=>L+(t-from)/(to-from)*(c.w-L-R);
function find(a,t){let lo=0,hi=a.length;while(lo<hi){const m=lo+hi>>1;a[m][0]<t?lo=m+1:hi=m}return lo}
function visible(a){return a.slice(Math.max(find(a,from)-1,0),find(a,to)+1)}
function begin(id,h){const e=$(id),d=devicePixelRatio||1,w=e.clientWidth;if(e.width!==Math.round(w*d)||e.height!==h*d){e.width=Math.round(w*d);e.height=h*d;e.style.height=h+'px'}const g=e.getContext('2d');g.setTransform(d,0,0,d,0,0);g.clearRect(0,0,w,h);g.font='12px system-ui,sans-serif';return{e,g,w,h}}
function step(span,n){const r=span/n,p=10**Math.floor(Math.log10(r));return[1,2,5,10].map(k=>k*p).find(k=>k>=r)}
function times(c,y){const s=step(to-from,Math.max(3,(c.w-L)/110));c.g.fillStyle=css('--soft');c.g.strokeStyle=css('--line');c.g.textAlign='center';for(let t=Math.ceil(from/s)*s;t<=to;t+=s){const x=Math.round(X(c,t))+.5;c.g.beginPath();c.g.moveTo(x,0);c.g.lineTo(x,y);c.g.stroke();c.g.fillText((t/1000).toFixed(s<1?4:s<10?3:s<100?2:s<1000?1:0),Math.min(x,c.w-22),y+15)}}
function lanes(){const n=D.rows.length,c=begin('lanes',n*62+26),g=c.g;c.hits=[];times(c,n*62);
 D.rows.forEach((r,k)=>{const y=k*62+8;g.fillStyle=css('--ink');g.textAlign='left';g.fillText(r.name,0,y+20);const v=visible(r.items),many=v.length>(c.w-L)/3;
  for(const x of v){const a=Math.max(X(c,x[0]),L),b=Math.min(X(c,x[0]+Math.min(x.stay||8,250)),c.w-R);if(b<=L)continue;g.fillStyle=colour(x[1]);const w=b-a;g.fillRect(a,many&&x[1]===1?y+17:y,w>4?w-2:Math.max(w,.6),many&&x[1]<2?15:32);
   if(w>86){g.fillStyle='#fff';g.textAlign='center';g.fillText(x[2],(a+b)/2,y+20,w-8)}c.hits.push([a,Math.max(b,a+3),y,y+38,x,r.name])}
  g.fillStyle=css('--bad');for(const x of v)if(x[4]){const a=Math.max(X(c,x[0]),L),b=Math.min(X(c,x[0]+Math.min(x.stay||8,250)),c.w-R);if(b>L)g.fillRect(a,y+33,Math.max(b-a-1,3),5)}});
 if(n===2&&to-from<=500){const by=new Map(D.rows[1].items.map(x=>[x[3]+' '+x[2],x]));g.strokeStyle=css('--soft');for(const x of visible(D.rows[0].items)){const o=by.get(x[3]+' '+x[2]);if(!o)continue;const a=X(c,x[0]),b=X(c,o[0]);if(a<L||b>c.w-R)continue;g.beginPath();g.moveTo(a,40);g.lineTo(b,70);g.stroke()}}
 g.strokeStyle=css('--bad');g.lineWidth=2;for(const x of visible(D.lost)){const a=X(c,x[0]);if(a<L||a>c.w-R)continue;g.beginPath();g.moveTo(a-4,44);g.lineTo(a+4,52);g.moveTo(a+4,44);g.lineTo(a-4,52);g.stroke();c.hits.unshift([a-7,a+7,40,56,x,'lost'])}g.lineWidth=1;return c}
function dots(id,items,low,high,h,value,look,text,marks){const c=begin(id,h+24),g=c.g,Y=v=>h-6-(Math.min(Math.max(v,low),high)-low)/(high-low)*(h-14);c.hits=[];times(c,h);g.textAlign='right';for(const m of marks){g.strokeStyle=css('--line');g.beginPath();g.moveTo(L,Y(m)+.5);g.lineTo(c.w-R,Y(m)+.5);g.stroke();g.fillStyle=css('--soft');g.fillText(m,L-8,Y(m)+4)}
 const v=visible(items),s=v.length>1500?1.5:v.length>300?2.5:4;for(const x of v){const a=X(c,x[0]);if(a<L||a>c.w-R)continue;const y=Y(value(x)),[col,hollow]=look(x);g.beginPath();g.arc(a,y,s,0,7);g.strokeStyle=g.fillStyle=col;hollow?g.stroke():g.fill();c.hits.push([a-6,a+6,y-6,y+6,x,text(x)])}return c}
let drawn=[];const near=(v,def)=>{const s=v.map(x=>x[1]).sort((a,b)=>a-b);const a=s[Math.floor(s.length*.005)],b=s[Math.floor(s.length*.995)],k=step(Math.max(b-a,4)*1.2,4);const lo=Math.floor(a/k)*k,hi=Math.ceil(b/k)*k;const m=[];for(let i=lo;i<=hi+1e-9;i+=k)m.push(+i.toFixed(2));return[lo,hi,m]};const DR=D.delay.length?near(D.delay):null;
function draw(){drawn=[lanes(),dots('gaps',app.items,0,60,190,x=>x.stay,x=>[colour(x[1])],x=>x[2]+': '+x.stay.toFixed(2)+' ms',[0,8.3,16.7,33.3,50])];
 if(D.phase.length)drawn.push(dots('phase',D.phase,-.5,.5,150,x=>x[2]-x[1],x=>[css('--made'),x[3]],x=>'asked '+x[1].toFixed(2)+', seen '+x[2].toFixed(2),[-.5,-.25,0,.25,.5]));
 if(DR)drawn.push(dots('delay',D.delay,DR[0],DR[1],150,x=>x[1],x=>[css('--soft')],x=>x[1].toFixed(2)+' ms',DR[2]))}
function set(a,b){const w=Math.min(Math.max(b-a,20),D.end);from=Math.min(Math.max(a,0),D.end-w);to=from+w;draw()}
function hover(c,ev){const r=c.e.getBoundingClientRect(),x=ev.clientX-r.left,y=ev.clientY-r.top;const h=c.hits.find(h=>x>=h[0]&&x<=h[1]&&y>=h[2]&&y<=h[3]);if(!h){tip.style.display='none';return}
 const i=h[4];tip.textContent=h[5]==='lost'?i[2]+', put up at '+(i[0]/1000).toFixed(4)+' s. '+i[3]:c.e.id==='lanes'?h[5]+': '+i[2]+(i[1]===1?' (generated)':'')+', from '+(i[0]/1000).toFixed(4)+' s, '+i.stay.toFixed(2)+' ms'+(i[4]?'. '+i[4]:''):(i[0]/1000).toFixed(4)+' s, '+h[5];tip.style.display='block';tip.style.left=Math.min(ev.clientX+14,innerWidth-tip.offsetWidth-8)+'px';tip.style.top=ev.clientY+16+'px'}
for(const id of['lanes','gaps','phase','delay']){const e=$(id);let grab=null;e.addEventListener('wheel',v=>{v.preventDefault();const r=e.getBoundingClientRect(),p=Math.min(Math.max((v.clientX-r.left-L)/(r.width-L-R),0),1),t=from+p*(to-from),k=Math.exp(v.deltaY*.0015),w=(to-from)*k;set(t-p*w,t-p*w+w)},{passive:false});
 e.addEventListener('pointerdown',v=>{grab=[v.clientX,from,to];e.setPointerCapture(v.pointerId)});e.addEventListener('pointerup',()=>grab=null);e.addEventListener('pointerleave',()=>tip.style.display='none');
 e.addEventListener('pointermove',v=>{if(grab){const d=(v.clientX-grab[0])/(e.clientWidth-L-R)*(grab[2]-grab[1]);set(grab[1]-d,grab[2]-d)}else{const c=drawn.find(c=>c.e===e);c&&hover(c,v)}})}
$('all').onclick=()=>set(0,D.end);document.querySelectorAll('button[data-s]').forEach(b=>b.onclick=()=>{const w=b.dataset.s*1000,m=to-from>=D.end-1?D.end/2:(from+to)/2;set(m-w/2,m+w/2)});
if(!D.phase.length)$('phasebox').remove();if(!DR)$('delaybox').remove();
function table(id,heads,list,last){const t=document.createElement('table'),h=t.insertRow();for(const n of heads){const e=document.createElement('th');e.textContent=n;h.append(e)}for(const x of list.slice(0,300)){const r=t.insertRow();r.onclick=()=>{set(x[0]-100,x[0]+100);scrollTo({top:$('lanes').offsetTop-120})};r.style.cursor='pointer';[(x[0]/1000).toFixed(3),x[2],x[last]].forEach(v=>r.insertCell().textContent=v)}$(id).append(t);if(list.length>300)$(id).append((list.length-300)+' more')}
const torn=app.items.filter(x=>x[4]);if(torn.length)table('torn',['Shown at, s','Which','What it is made of'],torn,4);else $('tornbox').remove();
if(D.lost.length)table('lost',['Put up at, s','Which','Where it went'],D.lost,3);else $('lost').textContent=D.rows.length>1?'None.':'Not known without both files.';
addEventListener('resize',draw);matchMedia('(prefers-color-scheme:dark)').addEventListener('change',draw);draw();
</script></body></html>
'''


def write_page(a, path, lines):
    escape = lambda text: text.replace('&', '&amp;').replace('<', '&lt;')
    sub = 'R: the title\'s own frame and its number. G a..b at 0.5: generated between the frames a and b, half way.'
    if 'by' in a:
        sub += " On the app's screen: " + a['by'] + '.'
    text = PAGE.replace('@SUB@', escape(sub)).replace('@VERDICT@', escape('\n'.join(lines))).replace('@DATA@', json.dumps(page_data(a), separators=(',', ':')).replace('</', '<\\/'))
    with open(path, 'w', encoding='utf-8') as file:
        file.write(text)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('app', nargs='?')
    parser.add_argument('--host')
    parser.add_argument('--page')
    parser.add_argument('--list', action='store_true')
    args = parser.parse_args()
    if not args.app and not args.host:
        parser.error('the file of the app or that of the host is needed')
    a = analyse(args.app, args.host)
    if not any(row.items for row in a['rows']):
        sys.exit('no picture was shown')
    if args.list:
        print('\n'.join(listed(a)))
        return
    lines = verdict(a)
    print('\n'.join(lines))
    if args.page:
        write_page(a, args.page, lines)


if __name__ == '__main__':
    main()
