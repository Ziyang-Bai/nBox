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


def launch(work, media, keys):
    shutil.copy(media / 'flash.bin', work)
    for name in ('frames', 'saved.conf', 'result'):
        (work / name).unlink(missing_ok=True)
    subprocess.run(['headless/firebird-headless', '--boot1', 'boot1.bin', '--flash', 'flash.bin',
                    '--snapshot', 'start.snapshot'], cwd=work, timeout=90, check=True,
                   input=('.E...' + keys).encode(), stdout=subprocess.DEVNULL)


def session(work, media, keys):
    # Hold Ctrl+Esc across a polling interval after the save dialog closes.
    exit_keys = '...Q..q..............' if (work / 'nBOX-X.tns').exists() else 'Qq....'
    launch(work, media, keys + exit_keys + 'G')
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
    session(work, media, 'S1?sP#ET..?PET..KDKd..#')
    frames = (work / 'frames').read_bytes()
    panel, prompt = frames[:153600], frames[153600:]
    red = [i // 2 % 320 for i in range(0, len(panel), 2) if panel[i:i+2] == b'\x00\xa8']
    assert red and max(red) - min(red) < 16

    def glyph(column):
        x = column * 8 * 2
        return b''.join(prompt[i+x:i+x+16] for i in range(0, len(prompt), 640))

    assert any(glyph(4)) and any(glyph(7))
    assert glyph(4) == glyph(5) == glyph(6) == glyph(8) != glyph(7)
    assert any(glyph(9)) and glyph(9) == glyph(10) != glyph(8)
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


def test_dbx(work, media):
    for core in ('normal', 'dynamic'):
        (work / 'input.conf').write_text(f'[dosbox]\nmemsize=2\n[cpu]\ncore={core}\n'
                                         '[autoexec]\n@mount c .\n@c:\n@cls\n')
        # Enter "echo 101>o" on the emulated keypad. Shift+period types '>'.
        launch(work, media, '..echo 101S_soE..exitE.....R')
        assert (work / 'result').read_text().strip() == '101', core

    # Enable auto timing, change the starting budget, then reopen and switch back.
    auto = session(work, media, 'DMd+v+D0dE')
    config = configparser.ConfigParser(allow_no_value=True)
    config.read_string(auto)
    assert config['cpu'].getboolean('autocycles') and config['cpu'].getint('cycles') == 1100
    (work / 'input.conf').write_text(auto)
    config.read_string(session(work, media, 'DMd-D0dE'))
    assert not config['cpu'].getboolean('autocycles') and config['cpu'].getint('cycles') == 1100

    # More uses the DOSBox-X property lists; keep the CPU budget on the next save.
    (work / 'input.conf').write_text('[cpu]\ncputype=386\ncycles=1100\n[serial]\nserial1=dummy\n')
    config.clear()
    config.read_string(session(work, media, 'DMd>>>E+XvvEv+XD0dE'))
    assert config['cpu']['cputype'] == '386_prefetch'
    assert config['serial']['serial1'] == 'disabled'
    assert config['cpu'].getint('cycles') == 1100

    # Stage a physical shortcut and a startup command together, then boot the saved file.
    (work / 'input.conf').write_text('[autoexec]\n@mount c .\n@c:\n')
    bind = 'DMd>>^^E>>Evvvvv>>E<<^^^^^ETX'
    startup = 'vE^Eecho 101S_soEX'
    edited = session(work, media, bind + startup + 'D0dE')
    assert '1=Shift+1' in edited and 'echo 101>o' in edited, edited
    (work / 'input.conf').write_text(edited)
    launch(work, media, '....exitE..............R')
    assert (work / 'result').read_text().strip() == '101'
    launch(work, media, '....echo 101S_soE..exitE..............R')
    assert (work / 'result').read_text().strip() == '!0!'

    # Discard both edits, then clear just the binding and the last startup command.
    clear = 'DMd>>^^E>>BXvE^^BX'
    assert session(work, media, clear + 'XE') == edited
    cleared = session(work, media, clear + 'D0dE')
    assert 'Shift+1' not in cleared and cleared.endswith('[autoexec]\n@mount c .\n@c:\n'), cleared

    # Video and DOS use numeric and compound values alongside enumerated properties.
    (work / 'input.conf').write_text('[cpu]\nisapnpbios=false\nsegment limits=true\n'
                                     '[video]\nvmemsize=-1\nvmemsizekb=0\n'
                                     'scanline render on demand=auto\nskip render if nothing changed=auto\n')
    more = 'DMd>>>Evvv+X^E+X^Evv++v+v+v+X^^^E^^+++v+X'
    config.clear()
    config.read_string(session(work, media, more + 'D0dE'))
    assert not config['cpu'].getboolean('segment limits') and config['cpu'].getboolean('isapnpbios')
    assert config['video'].getint('vmemsize') == 1 and config['video'].getint('vmemsizekb') == 64
    assert config['video'].getboolean('scanline render on demand')
    assert config['video'].getboolean('skip render if nothing changed')
    assert config['dos']['ver'] == '6.22' and config['config']['country'] == '1,437'

    # Select the DOS profile. The remapped key and the output file both belong to it.
    profile = work / 'vm.conf'
    profile.write_text('[keymap]\n1=Shift+1\n[autoexec]\n@mount c .\n@c:\n')
    launch(work, media, 'vE.....echo 101S_soE..exitE.........V')
    assert (work / 'result').read_text().strip() == '!0!'
    profile.unlink()


def test_game_disk(work, media):
    payload = bytes(range(256)) * 33 + b'end'
    (work / 'game.dat').write_bytes(payload)
    (work / 'input.conf').write_text('[autoexec]\n@mount d .\n'
                                     '@if exist c:\\data\\test.dat echo 101>d:\\o\n')
    drives = 'DMd>>Evv'
    create = 'EvE-E....'
    # GAME -> C:\\, then export to its sibling OUT.
    copy_in = 'TEvvEEE..E'
    copy_out = 'TvEvEvvvEEE..E'
    remember = 'TvvEEXX'
    # Reopen Test, move past GAME, OUT and DISK1.IMG, then launch nBOX-X again.
    reopen = 'Q.q.........E..vvvE....'
    launch(work, media, drives + create + copy_in + copy_out + remember + reopen + 'Q.q.........GFR')
    assert (work / 'export.dat').read_bytes() == payload
    saved = configparser.ConfigParser(allow_no_value=True)
    saved.read(work / 'saved.conf')
    assert saved['drives']['c'].lower().endswith('/test/disk1.img.tns')
    assert not saved['drives'].getboolean('readonly')
    assert (work / 'result').read_text().strip() == '101'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('firebird', type=Path)
    parser.add_argument('media', type=Path)
    parser.add_argument('binary', nargs='?', type=Path, default=Path('nBOX.tns'))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        prepare(work, args.firebird, args.media)
        if args.binary.name == 'nBOX-X.tns':
            shutil.copy(args.binary, work / 'nBOX-X.tns')
            test_dbx(work, args.media)
            test_game_disk(work, args.media)
            print('nBOX-X DOS commands, disk transfers and startup mount passed')
        else:
            shutil.copy(args.binary, work / 'nBOX.tns')
            test(work, args.media)
            print('nBOX settings and zoom passed')
