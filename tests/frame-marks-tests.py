"""tools/frame-marks.py with a made-up session whose faults are known: frame-marks-tests.py [folder that keeps the files]"""
import importlib.util
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, '..', 'tools', 'frame-marks.py')
spec = importlib.util.spec_from_file_location('frame_marks', TOOL)
fm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fm)

EVERY = 30000           # us between two of the title's frames
START = (1 << 32) - 9 * EVERY + 5000000000  # the low half of the clock turns over soon after it begins
APART = -123456789      # the app's clock less the host's
WAY = 12000             # from put up to shown


def session(blend=False):
    """2x: G n at n, R n half a frame later. Each kind of fault once or twice."""
    host, app, number, shown = [], ['kytylink marks 1', 'agreed %d 1280 720 72000 100000' % (START + APART)], 0, 0
    lines = []  # (time, text)
    for n in range(1, 201):
        flip = START + n * EVERY
        for made in ([True] if n > 1 else []) + [False]:
            shown += 1
            ident = 1000 + shown
            at = flip + (0 if made else EVERY // 2)
            phase = 0.5 if made else 0
            mark_at = at if made else flip
            lines.append((at, 'N %.6f %d %s %d %d %.4f %d %.6f' % (at / 1e6, ident, 'made' if made else 'real', n, 1 if made else 0, phase, shown, mark_at / 1e6)))
            lines.append((at + 100, 'V %.6f %d' % ((at + 100) / 1e6, ident)))
            if made and n == 40:
                lines.append((at, 'S %.6f %d 0 spare' % (at / 1e6, ident)))
                continue
            number += 1
            lines.append((at, 'S %.6f %d %d taken' % (at / 1e6, ident, number)))
            if n in (60, 61) and made:
                lines.append((at + 3000, 'X %.6f %d %s' % ((at + 3000) / 1e6, number, 'crowded' if n == 60 else 'passed')))
                continue
            lines.append((at + 3000, 'K %.6f %d 50000 %.6f 0 2' % ((at + 3000) / 1e6, number, at / 1e6)))
            if n == 80 and not made:
                continue  # lost on the way
            seen = at + WAY + APART
            app.append('picture %d %d %d %d %d %d 0 %d %d 1280 720 420 hdr 50000' % (number, number, at + 3000, seen - 2000, seen - 1000, seen, APART + 40, 200 if n % 50 else 80))
            a, b = fm.bar_at(START + (n - 1) * EVERY), fm.bar_at(flip)
            bar = '%.3f 2.00' % (b if not made else (a + b) / 2) if not (made and b < a) else '- -'
            if made and blend:
                bar = '%.3f %.2f' % ((a + b) / 2, 2 + b - a)
            if n == 100 and made:
                app.append('mark %d broken - - - - - - - -' % number)
            else:
                app.append('mark %d %s %d %d %d %d %d %s 0.90' % (number, 'made' if made else 'real', n, 1 if made else 0, 128 if made else 0, shown % 256, mark_at % (1 << 32), bar))
    host = ['F 1.0'] + [text for _, text in sorted(lines, key=lambda x: x[0])] + ['H %.6f 72000' % (START / 1e6), 'N 12']  # (the last line is cut off)
    return app, host


def check(is_right, what):
    if not is_right:
        sys.exit('frame-marks-tests: ' + what)


def near(a, b, by):
    return abs(a - b) <= by


def main():
    keep = sys.argv[1] if len(sys.argv) > 1 else None
    with tempfile.TemporaryDirectory() as made_up:
        folder = keep or made_up
        app, host = os.path.join(folder, 'app.txt'), os.path.join(folder, 'host.txt')

        def write(lines_app, lines_host):
            for path, lines in ((app, lines_app), (host, lines_host)):
                with open(path, 'w', encoding='utf-8') as file:
                    file.write('\n'.join(lines))

        write(*session())
        a = fm.analyse(app, host)
        check(a['other'] == 0, 'the strips and the host say the same')
        check(sorted(why for _, _, why in a['lost']) == ['crowded', 'passed', 'spare', 'way'], 'where the missing ones went: %s' % a['lost'])
        check(not a['app'].back and not a['tv'].back and not a['app'].same, 'the order is right')
        check(near(a['title'].rate(), 1e6 / EVERY, .01) and near(a['tv'].rate(), 2e6 / EVERY, .1), 'how many a second')
        check(near(fm.spread(a['delay'])['p50'], (WAY + EVERY / 2 - 40) / 1e6, 2e-5), 'from the flip to the screen: %s' % fm.spread(a['delay']))
        check(near(a['apart'].error, 40e-6, 1e-9), 'how exact that is')
        check(near(fm.spread([d for _, d in a['steady']])['sd'], 0, 1e-6), 'even motion is even')
        phase = [p.phase_seen for p in a['pictures'] if p.phase_seen is not None]
        check(len(phase) > 150 and all(near(x, .5, .02) for x in phase) and not any(p.blend for p in a['pictures']), 'the phase')
        check(near(fm.spread(a['app'].of(True))['p50'], .015, 1e-5) and len(a['app'].gaps) == 394, 'how long each stays: %d' % len(a['app'].gaps))

        # Without the host's file the strips alone say the same, but not where the missing ones went.
        alone = fm.analyse(app, None)
        check(alone['gaps_in_count'] == 5 and not alone['app'].back, 'missing in the count: %s' % alone['gaps_in_count'])
        check(len(alone['delay']) == len(a['delay']) and near(fm.spread(alone['delay'])['p50'], fm.spread(a['delay'])['p50'], 2e-6), 'the time in the strip, over the turn of its low half')

        # Two pictures laid over each other are not one in between.
        write(*session(blend=True))
        mixed = [p.blend for p in fm.analyse(app, host)['pictures'] if p.phase_seen is not None]
        check(len(mixed) > 150 and all(mixed), 'two laid over each other')

        # Two that change places, and one that is shown twice.
        lines_app, lines_host = session()
        at = [i for i, line in enumerate(lines_host) if line.startswith('V ')]
        ids = [lines_host[i].split()[2] for i in at[50:53]]
        for i, ident in zip(at[50:53], [ids[1], ids[0], ids[0]]):
            lines_host[i] = lines_host[i].rsplit(' ', 1)[0] + ' ' + ident
        write(lines_app, lines_host)
        wrong = fm.analyse(None, host)
        check(len(wrong['tv'].back) == 1 and len(wrong['tv'].same) == 1 and 'app' not in wrong, 'the wrong order is seen: %d, %d' % (len(wrong['tv'].back), len(wrong['tv'].same)))

        # A generated picture that the GPU has done 4 ms after it was handed over.
        lines_app, lines_host = session()
        later = []
        for line in lines_host:
            later.append(line)
            if line.startswith('V ') and int(line.split()[2]) % 2 == 0:
                later.append('D %.6f' % (float(line.split()[1]) + .004))
        write(lines_app, later)
        done = fm.analyse(None, host)['tv']
        check(near(fm.spread(done.of(True))['p50'], .011, 1e-5) and near(fm.spread(done.of(False))['p50'], .019, 1e-5), 'when the GPU has done it')

        # As it is called.
        write(*session())
        page = os.path.join(folder, 'page.html')
        said = subprocess.run([sys.executable, TOOL, app, '--host', host, '--page', page], capture_output=True, text=True, check=True).stdout
        check('order: right' in said and '1 real' in said and 'asked 0.500, seen 0.500' in said, 'what it says:\n' + said)
        with open(page, encoding='utf-8') as file:
            text = file.read()
        check('@DATA@' not in text and 'http' not in text and 'src=' not in text, 'the page needs nothing from elsewhere')
        rows = subprocess.run([sys.executable, TOOL, '--host', host, '--list'], capture_output=True, text=True, check=True).stdout.splitlines()
        check(len(rows) == 399 and rows[0].endswith('R 1') and rows[1].endswith('G 1..2 at 0.50'), 'the list: %s' % rows[:2])
    print('frame-marks-tests: ok')


main()
