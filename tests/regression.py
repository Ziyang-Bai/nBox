"""Run from the project root: python3 tests/regression.py FIREBIRD_SRC NDLESS_DIR"""
import argparse
import configparser
import gzip
from pathlib import Path
import shutil
import subprocess
import tempfile


def prepare(work, source, media):
    for name in ('core', 'headless'):
        shutil.copytree(source / name, work / name, ignore=shutil.ignore_patterns('*.o'))
    shutil.copy(source / 'keymap.h', work)
    headless = work / 'headless'
    (headless / 'main.cpp').rename(headless / 'headless_main.cpp')
    shutil.copy(Path(__file__).with_name('firebird.cpp'), headless / 'main.cpp')
    subprocess.run(['make', '-s', '-j4'], cwd=headless, check=True)

    # Firebird restores both paths from emu_snapshot.header before opening flash.
    with gzip.open(media / 'installed.snapshot', 'rb') as src, gzip.open(work / 'start.snapshot', 'wb', 1) as dst:
        dst.write(src.read(8))
        for name in ('boot1.bin', 'flash.bin'):
            path = src.read(512).split(b'\0')[0].replace(b'\\', b'/')
            if path.split(b'/')[-1] != name.encode():
                raise ValueError('Unexpected Firebird snapshot header')
            dst.write(name.encode().ljust(512, b'\0'))
        shutil.copyfileobj(src, dst)
    shutil.copy(media / 'boot1.bin', work)


def session(work, media, keys):
    shutil.copy(media / 'flash.bin', work)
    for name in ('frames', 'saved.conf'):
        (work / name).unlink(missing_ok=True)
    # Open the last USB upload; after Ctrl+Esc wait for OS USB service to resume.
    subprocess.run(['headless/firebird-headless', '--boot1', 'boot1.bin', '--flash', 'flash.bin',
                    '--snapshot', 'start.snapshot'], cwd=work, timeout=90, check=True,
                   input=('.E...' + keys + 'Qq....G').encode(), stdout=subprocess.DEVNULL)
    return (work / 'saved.conf').read_bytes().decode()


def run(work, media, speed, keys, **expected):
    startup = '[autoexec]\r\n@echo off\r\necho KEEP\r\n'
    text = f'# local\r\n[sdl]\r\nsensitivity={speed}\r\n[cpu]\r\ncycles=fixed 2500\r\n' + startup
    (work / 'input.conf').write_bytes(text.encode())
    data = session(work, media, keys)
    assert data.startswith('# local\r\n') and data.endswith(startup), data
    config = configparser.ConfigParser(allow_no_value=True)
    config.read_string(data)
    for key, value in expected.items():
        section, prop = key.split('_')
        assert config[section][prop] == str(value), data


def test(work, media):
    # D/d hold/release Doc. Arrows move the pad; E confirms and X goes back.
    menu = 'DMd'
    save = 'D0dE'
    # First launch creates the file. Reopen it and change the saved speed again.
    (work / 'input.conf').unlink(missing_ok=True)
    created = session(work, media, 'D*d' + menu + '<EE')
    assert 'sensitivity=125' in created.replace(' ', '')
    (work / 'input.conf').write_bytes(created.encode())
    reopened = session(work, media, 'D*d' + menu + save)
    assert 'sensitivity=150' in reopened.replace(' ', '')
    # Increase via Doc, then through Display & mouse. Wrap OSD and follow backwards.
    run(work, media, 990, 'D*d' + menu + '>-vvv-v-v+' + save,
        sdl_sensitivity=1000, sdl_osd=2, sdl_follow=3, sdl_margin=3, cpu_cycles='fixed 2500')
    run(work, media, 10, 'D/d' + menu + '+vv+vv-' + save,
        sdl_sensitivity=1, cpu_cycles='auto', cpu_core='dynamic', dosbox_machine='hercules')
    run(work, media, 100, 'D*=dDHd' + menu + '-' + save,
        sdl_sensitivity=100, sdl_osd=1, cpu_cycles='max')
    # Escape can cancel the discard prompt or abandon both live and restart-only edits.
    run(work, media, 100, menu + 'v+v+XE' + menu + save, cpu_cycles='fixed 2500')
    run(work, media, 100, menu + 'v+XX' + save, cpu_cycles='fixed 2600')
    run(work, media, 100, menu + '>^+<<vEE' + menu + save, sdl_sensitivity=100)
    run(work, media, 150, menu + '<vvEE' + save,
        cpu_cycles='fixed 1000', cpu_core='normal', sdl_sensitivity=100, dosbox_memsize=2)
    run(work, media, 100, menu + '>>E+vvv+XvEv+XvvvEvvvv+X' + save,
        cpu_cputype='386', render_aspect='true', mixer_rate=48000, serial_serial1='disabled')
    # Compare the DOS prompt's glyphs for Shift+1, Shift+?! and the virtual !.
    (work / 'input.conf').write_text('[sdl]\nmargin=0\n[autoexec]\n@cls\n')
    session(work, media, 'S1?sP#ET..?DKdET..#')
    frames = (work / 'frames').read_bytes()
    panel, prompt = frames[:153600], frames[153600:]
    red = [i // 2 % 320 for i in range(0, len(panel), 2) if panel[i:i+2] == b'\x00\xa8']
    assert red and max(red) - min(red) < 16

    def glyph(column):
        x = column * 8 * 2
        return b''.join(prompt[i+x:i+x+16] for i in range(0, len(prompt), 640))

    assert any(glyph(4)) and any(glyph(7))
    assert glyph(4) == glyph(5) == glyph(6) == glyph(8) != glyph(7)
    # Change the side margin while zoomed. The left source column stays anchored.
    run(work, media, 100, 'DZd..#' + menu + 'v+Tvvvv++++++++v-' + save + '..#',
        cpu_cycles='fixed 2600', sdl_sensitivity=75, sdl_margin=12)
    frames = (work / 'frames').read_bytes()
    assert len(frames) == 2 * 320 * 240 * 2
    before, after = frames[:153600], frames[153600:]
    assert before != after and any(after)
    for y in range(240):
        row = y * 640
        assert before[row+8:row+600] == after[row+24:row+616], y
        assert not any(after[row:row+24] + after[row+616:row+640]), y


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firebird', type=Path)
    parser.add_argument('media', type=Path)
    parser.add_argument('binary', nargs='?', type=Path, default=Path('nBOX.tns'))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        prepare(work, args.firebird, args.media)
        shutil.copy(args.binary, work / 'nBOX.tns')
        test(work, args.media)
    print('nBOX settings and zoom passed')
