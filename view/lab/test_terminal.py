"""Drive the built terminal client on an isolated PTY. No display or user input."""
import os
import pty
import select
import signal
import subprocess
import sys
import termios
import time


road = '--road' in sys.argv[2:]
forest = '--forest' in sys.argv[2:]
village = '--village' in sys.argv[2:]
sheet = '--sheet' in sys.argv[2:]
menus = '--menus' in sys.argv[2:]
snapshot = '--snapshot' in sys.argv[2:]
title = 'Emberford' if village or sheet else 'Stillwater Wood' if forest else "The King's Road" if road else 'Lantern Bend'


def read_frame(fd, quiet=0.04):
    result = bytearray()
    until = time.monotonic() + 3
    while time.monotonic() < until:
        if not select.select([fd], [], [], quiet if result else 1)[0]:
            break
        result += os.read(fd, 65536)
    assert result, 'no terminal output'
    return result.decode('utf-8')


def exercise(*flags, locale='C.UTF-8', color='truecolor'):
    master, slave = pty.openpty()
    termios.tcsetwinsize(slave, (37, 54))
    original = termios.tcgetattr(slave)
    env = dict(os.environ, LC_ALL=locale, TERM='xterm-256color', COLORTERM=color)
    if '--rgb' in flags:
        env['NO_COLOR'] = '1'  # explicit colour request overrides auto-detection
    else:
        env.pop('NO_COLOR', None)
    inputs = ['snapshot/inn.json'] if snapshot else []
    proc = subprocess.Popen([sys.argv[1], *inputs, '--paused', *flags], stdin=slave, stdout=slave,
                            stderr=subprocess.PIPE, env=env)

    def key(data):
        os.write(master, data)
        return read_frame(master)

    def resize(rows, cols):
        termios.tcsetwinsize(slave, (rows, cols))
        proc.send_signal(signal.SIGWINCH)
        return read_frame(master)

    try:
        initial = read_frame(master)
        assert '\033[?1049h' in initial and '\033[?25l' in initial
        if menus or snapshot:
            assert 'Aldric' in initial and 'HP 32/38' in initial and 'Pocket' not in initial
        else:
            assert title in initial and 'paused' in initial
        assert not (termios.tcgetattr(slave)[3] & (termios.ICANON | termios.ECHO))
        if '--mono' in flags or '--ascii' in flags or locale == 'C':
            assert initial.isascii() and (menus or snapshot or 'ASCII fallback' in initial)
            if menus or snapshot:
                key(b'7i')
                assert 'Longsword' in resize(18, 42)
            if '--mono' in flags:
                assert '[38;' not in initial and '[48;' not in initial
            os.write(master, b'q')
        elif not color:
            assert '[38;5;' in initial and '[48;2;' not in initial
            proc.send_signal(signal.SIGTERM)
        elif snapshot:
            assert '@' in initial and '&' in initial
            # At 54x37, (5,4) begins at column 17 and row 16.
            assert 'creature' in key(b'\033[<0;17;16M')
            key(b'c2K\033[A\033[A\r')
            assert 'Chain mail makes quiet' in resize(18, 42)
            key(b'6I')
            assert 'At hip' not in resize(37, 68)
            key(b'\r')
            assert 'At hip' in resize(37, 68)
            key(b'I')
            assert 'Copper Finch' in resize(37, 54)
            assert '[2J' not in key(b'3.')
            proc.send_signal(signal.SIGINT)
        elif menus:
            assert not select.select([master], [], [], .2)[0], 'paused session emitted output'
            assert '[2J' not in key(b'\033[<0;4;3M')
            assert 'Strength' in resize(37, 54)
            key(b'6K\033[A\033[A')
            assert 'Stealth' in resize(18, 42)
            key(b'\r')
            assert 'Chain mail makes quiet travel hard.' in resize(18, 42)
            key(b'K')
            assert 'Emberford' in resize(37, 54)
            key(b'I')
            inventory = resize(37, 68)
            assert 'Aldric Vale' in inventory and 'Longsword' in inventory and 'At hip' not in inventory
            key(b'\r')
            assert 'At hip' in resize(37, 68)
            key(b'I')
            assert 'Emberford' in resize(37, 68)
            key(b'7k')
            assert '42 x 18' in resize(12, 30)
            assert 'Stealth' in resize(37, 54)
            key(b'?')
            assert '5 Pocket' in resize(37, 54)
            key(b'6ksS3n]]]')
            assert 'Copper Finch' in resize(37, 54)
            key(b'h')
            os.write(master, b'G')
            assert '[2J' not in read_frame(master)
            proc.send_signal(signal.SIGINT)
        elif sheet:
            assert '[5 Folio]' in initial and 'Aldric Vale' in initial and 'I Sheet' in initial
            assert not select.select([master], [], [], .2)[0], 'paused session emitted output'

            def expect(data, label):
                assert '[2J' not in key(data)
                assert 'Controls' in key(b'?')
                assert label in key(b'?'), label

            expect(b'3n', 'Night / Rain')
            expect(b'6', '[6 Ledger]')
            expect(b'7', 'M Show')
            expect(b'm', 'Aldric Vale')
            # Select the overlaid panel and inspect a skill via mouse.
            expect(b'\033[<0;43;9M', '[1 Profile]')
            expect(b'\033[C', '[2 Skills]')
            expect(b'\033[<0;8;12M', 'Climbing')
            expect(b'\033[B', 'Conceal')
            assert 'Resize' in resize(12, 30)
            assert 'Conceal' in resize(18, 42)
            expect(b'3', '[3 Pack]')
            # The unchanged space in 'Coin purse' can split the ANSI update.
            expect(b'\033[A', 'Also holds 7 sp and 3 cp.')
            expect(b'i', '[7 Veil]')
            assert '[7 Veil]' in resize(37, 68)
            expect(b'5z', 'Z Near')
            expect(b']]', 'Copper Finch')
            expect(b'k', 'Conceal')
            expect(b'i', '8/35')
            assert 'walking' in key(b'G')
            time.sleep(.55)
            key(b' ')
            key(b'?')
            held = key(b'?')
            assert 'paused' in held and '8/35' not in held
            proc.send_signal(signal.SIGINT)
        elif village:
            assert '[1 Glyph]' in initial and '1/35' in initial and 'G Visit' in initial
            assert not select.select([master], [], [], .2)[0], 'paused session emitted output'
            for shortcut, label in [(b'3', '[3 Hybrid]'), (b'n', 'E Rain'), (b']', 'Door at 40,30'),
                                    (b']', 'Common room'), (b']', '18/35'), (b'4', '[4 Map]')]:
                assert '[2J' not in key(shortcut)
                assert 'Controls' in key(b'?')
                assert label in key(b'?')
            # At 54 x 37 the hearth at (32,14) occupies column 20, row 13.
            assert 'Hearth' in key(b'\033[<0;20;13M')
            assert 'Resize' in resize(12, 30)
            assert 'Hearth' in resize(37, 68)
            key(b'h1')
            assert 'walking' in key(b'G')
            time.sleep(.55)
            key(b' ')
            key(b'?')
            held = key(b'?')
            assert 'paused' in held and '1/35' not in held
            proc.send_signal(signal.SIGINT)
        elif forest:
            assert '[1 Glyph]' in initial and 'D Night' in initial and 'G Walk' in initial
            assert not select.select([master], [], [], .2)[0], 'paused session emitted output'
            for shortcut, label in [(b'\t', '[3 Hybrid]'), (b']', '6/41'), (b']', '11/41'),
                                    (b'm', 'M Live'), (b'[', '6/41'), (b'h', '1/41'),
                                    (b'r', 'D Noon'), (b'ee', 'E Fog'), (b'4', '[4 Map]')]:
                assert '[2J' not in key(shortcut)
                assert 'Controls' in key(b'?')
                assert label in key(b'?')
            assert 'Unexplored' in key(b'\033[<0;12;7M')
            assert 'Resize' in resize(10, 30)
            assert 'Unexplored' in resize(37, 68)
            key(b'c')
            assert 'walking' in key(b'g')
            time.sleep(.6)
            key(b' ')
            key(b'?')
            held = key(b'?')
            assert 'paused' in held and '1/41' not in held
            proc.send_signal(signal.SIGINT)
        elif road:
            assert '[1 Glyph]' in initial and '[38;2;' in initial
            assert 'B Terminal' in initial and 'T Sparse' in initial and '2 Mosaic' not in initial
            assert all(label in initial for label in ('D Noon', 'E Clear', 'Y Summer', 'A Cycle'))
            assert not select.select([master], [], [], .2)[0], 'paused session emitted output'
            # Incremental redraws can omit letters shared by two labels.
            # Closing help restores a complete toolbar.
            for shortcut, label in [(b'\t', '[3 Hybrid]'), (b'\t', 'T Sparse'),
                                    (b't', 'T Quiet'), (b't', 'T Rich'), (b't', 'T Sparse')]:
                assert '[2J' not in key(shortcut)
                key(b'?')
                assert label in key(b'?')
            assert '▀' in key(b'2')
            assert 'Controls' in key(b'?')
            assert '[2 Mosaic]' in key(b'?')
            assert '▲' in key(b'3')
            # In a 54-column pane D Noon starts at column 11 on row 35.
            for shortcut, label in [(b'\033[<0;11;35M', 'D Sunset'), (b'y', 'Y Autumn'),
                                    (b'n', 'D Night'), (b'e', 'E Fog'), (b'a', 'A Stop'),
                                    (b'.', 'D 00:05'), (b'r', 'Y Summer')]:
                assert '[2J' not in key(shortcut)
                key(b'?')
                assert label in key(b'?')
            assert 'Bridge/River' in key(b'\033[<0;26;22M')
            assert 'X' in key(b'\033[C')
            assert 'X' not in key(b'c')
            assert 'Old' in key(b'o')
            assert 'New' in key(b'o')
            assert 'Ground' in key(b'l')
            assert '▀' in key(b'6')
            assert '▀' in key(b'7')
            assert any(0x2800 < ord(c) <= 0x28ff for c in key(b'w'))
            assert '▲' in key(b'w')
            assert 'Shadows off' in key(b's')
            assert 'Shadows off' not in key(b's')
            assert 'W' in key(b'4')
            assert '▲' in key(b'\t')
            assert 'Midnight' in key(b'b')
            assert 'Black' in key(b'b')
            assert 'Terminal' in key(b'b')
            assert 'Resize' in resize(10,34)
            restored = resize(37,68)
            assert '[3 Hybrid]' in restored and 'paused' in restored and 'Terminal' in restored
            assert '[2J' not in key(b'p')
            assert '[2J' not in key(b'.')
            assert 'live' in key(b' ')
            assert '[2J' not in read_frame(master)
            proc.send_signal(signal.SIGINT)
        else:
            assert '4 Mixed' in initial and '[38;2;' in initial
            assert not select.select([master], [], [], .2)[0], 'paused session emitted output'
            assert '▀' in key(b'3')
            assert '✦' not in key(b'1')
            assert '▀' in key(b'\t')
            assert 'Terminal laboratory' in key(b'?')
            assert 'Lantern Bend' in key(b'?')
            # Split a mouse press across read boundaries. Second tab starts at column 19.
            os.write(master, b'\033[<0;')
            time.sleep(.02)
            dots = key(b'21;4M')
            assert any(0x2800 < ord(c) <= 0x28ff for c in dots)
            assert 'Resize' in resize(10, 34)
            restored = resize(37, 68)
            assert '[2 Dots]' in restored and 'paused' in restored
            assert '[2J' not in key(b'.')
            assert 'live' in key(b' ')
            assert '[2J' not in read_frame(master)
            proc.send_signal(signal.SIGINT)
        assert proc.wait(timeout=3) == 0, proc.stderr.read()
        tail = read_frame(master)
        assert '\033[?1006l' in tail and '\033[?25h' in tail and '\033[?1049l' in tail
        assert termios.tcgetattr(slave) == original
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        proc.stderr.close()
        os.close(master)
        os.close(slave)


if __name__ == '__main__':
    exercise()
    exercise('--rgb')
    exercise('--ascii')
    exercise('--mono')
    exercise(locale='C')
    exercise(color='')
    print('6 PTY sessions passed, including resize, fallbacks and terminal restoration')
