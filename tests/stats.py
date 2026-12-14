#!/usr/bin/env python3

import fcntl
import json
import os
import pathlib
import sqlite3
import struct
import subprocess
import sys
import tempfile

BIN = str(pathlib.Path(sys.argv[1]).resolve())

def run(*args, env=None):
    p = subprocess.run([BIN, *map(str, args)], capture_output=True, env=env, timeout=10)
    assert p.returncode == 0, p.stderr.decode(errors='replace')
    assert not p.stderr, p.stderr
    return p.stdout.decode()

with tempfile.TemporaryDirectory(prefix='kor-stats-') as tmp:
    base = pathlib.Path(tmp)
    root, data, cache = [base / x for x in ('root', 'data', 'cache')]
    root.mkdir()
    data.mkdir()

    def write(path, text):
        p = root / path.lstrip('/')
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
        return p

    def packages(where=cache):
        return json.loads(run('packages', root, data, where))

    status = write('/var/lib/dpkg/status',
        'Package: one\nStatus: install ok installed\n\n'
        'Package: held\nStatus: hold ok installed\n\n'
        'Package: removed\nStatus: deinstall ok config-files\n\n'
        'Package: unpacked\nStatus: install ok unpacked\n')
    assert packages() == {'dpkg': 2}
    assert (cache / 'kor/packages-dpkg').exists()
    before = (cache / 'kor/packages-dpkg').stat().st_mtime_ns
    assert packages() == {'dpkg': 2}
    assert (cache / 'kor/packages-dpkg').stat().st_mtime_ns == before
    status.write_text(status.read_text() + '\nPackage: new\nStatus: install ok installed\n')
    assert packages()['dpkg'] == 3
    (cache / 'kor/packages-dpkg').write_text('corrupt cache')
    assert packages()['dpkg'] == 3
    (cache / 'kor/packages-dpkg').unlink()
    outside = base / 'untouched'
    outside.write_text('keep me')
    (cache / 'kor/packages-dpkg').symlink_to(outside)
    assert packages()['dpkg'] == 3 and outside.read_text() == 'keep me'
    assert not (cache / 'kor/packages-dpkg').is_symlink()
    blocked = base / 'not-a-directory'
    blocked.write_text('x')
    assert packages(blocked)['dpkg'] == 3

    write('/lib/apk/db/installed', 'P:first\nV:1\n\nP:second\nV:2\n')
    write('/var/lib/pacman/local/one-1.0/desc', '%NAME%\none\n')
    write('/var/lib/pacman/local/two-2.0/desc', '%NAME%\ntwo\n')
    (root / 'var/lib/pacman/local/partial').mkdir()
    assert packages() == {'dpkg': 3, 'pacman': 2, 'apk': 2}
    write('/var/lib/pacman/local/three-1.0/desc', '%NAME%\nthree\n')
    assert packages()['pacman'] == 3

    rpm = root / 'usr/lib/sysimage/rpm/rpmdb.sqlite'
    rpm.parent.mkdir(parents=True)
    db = sqlite3.connect(rpm)
    db.execute('pragma journal_mode=wal')
    db.execute('create table Name (pkg integer)')
    db.execute('create table Sigmd5 (pkg integer)')
    db.execute('insert into Sigmd5 values (1)')
    db.executemany('insert into Name values (?)', [(1,), (2,)])
    db.commit()
    assert packages()['rpm'] == 2
    db.execute('insert into Name values (3)')
    db.commit()
    assert packages()['rpm'] == 3
    db.close()
    assert packages()['rpm'] == 3

    ndb = rpm.with_name('Packages.db')
    slots = bytearray(b'Slot' + bytes(12)) * 512 + bytes(64)
    struct.pack_into('<4s4I', slots, 0, b'RpmP', 0, 1, 2, 5)
    struct.pack_into('<4s3I', slots, 32, b'Slot', 1, 512, 2)
    struct.pack_into('<4s3I', slots, 4096, b'Slot', 4, 514, 2)
    ndb.write_bytes(slots)
    assert packages()['rpm'] == 3
    rpm.unlink()
    assert packages()['rpm'] == 2
    slots[32:48] = b'Slot' + bytes(12)
    ndb.write_bytes(slots)
    with ndb.open('rb') as locked:
        fcntl.flock(locked, fcntl.LOCK_EX)
        assert 'rpm' not in packages()
    assert packages()['rpm'] == 1
    for offset, bad in [(0, 0), (4, 1), (12, 0xffffffff), (32, 0), (4104, 1), (4108, 3)]:
        invalid = slots.copy()
        struct.pack_into('<I', invalid, offset, bad)
        ndb.write_bytes(invalid)
        assert 'rpm' not in packages()
    ndb.unlink()
    ndb = root / 'var/lib/rpm/Packages.db'
    ndb.parent.mkdir(parents=True)
    ndb.write_bytes(slots)
    assert packages()['rpm'] == 1

    for kind, name, branch in [('app', 'org.example.App', 'stable'),
                               ('app', 'org.example.App', 'beta'),
                               ('runtime', 'org.example.Runtime', '1'),
                               ('runtime', 'org.example.Runtime.Locale', '1'),
                               ('runtime', 'org.example.Runtime.Debug', '1')]:
        p = root / 'var/lib/flatpak' / kind / name / 'x86_64' / branch
        (p / 'deployment').mkdir(parents=True)
        (p / 'active').symlink_to('deployment')
    app = root / 'var/lib/flatpak/app/org.example.App'
    (app / 'current').symlink_to('x86_64/stable')
    (root / 'var/lib/flatpak/app/org.example.Missing/x86_64/stable').mkdir(parents=True)
    p = data / 'flatpak/app/org.example.User/x86_64/stable/active'
    p.mkdir(parents=True)
    assert packages()['flatpak'] == 4
    marker = write('/var/lib/flatpak/.changed', '')
    assert packages()['flatpak'] == 4
    before = (cache / 'kor/packages-flatpak-system').stat().st_mtime_ns
    assert packages()['flatpak'] == 4
    assert (cache / 'kor/packages-flatpak-system').stat().st_mtime_ns == before
    p = root / 'var/lib/flatpak/app/org.example.App/x86_64/nightly/active'
    p.mkdir(parents=True)
    marker.write_text('updated')
    assert packages()['flatpak'] == 5
    duplicate = json.loads(run('packages', root, root / 'var/lib', cache))
    assert duplicate['flatpak'] == 4

    write('/sys/class/dmi/id/sys_vendor', 'ASUS\n')
    write('/sys/class/dmi/id/product_name', 'System Product Name\n')
    write('/sys/class/dmi/id/board_vendor', 'ASUSTeK COMPUTER INC.\n')
    write('/sys/class/dmi/id/board_name', 'TUF GAMING B760M-PLUS D4\n')
    assert run('host', root).strip() == 'ASUS TUF GAMING B760M-PLUS D4'
    write('/sys/class/dmi/id/sys_vendor', 'Acme\n')
    write('/sys/class/dmi/id/product_name', 'Acme Laptop\n')
    assert run('host', root).strip() == 'Acme Laptop'
    write('/sys/class/dmi/id/product_name', 'Default string\n')
    write('/sys/class/dmi/id/board_name', 'To Be Filled By O.E.M.\n')
    write('/sys/firmware/devicetree/base/model', 'ARM board\0')
    assert run('host', root).strip() == 'ARM board'
    write('/sys/devices/system/cpu/cpufreq/policy0/cpuinfo_max_freq', '3500000\n')
    write('/sys/devices/system/cpu/cpufreq/policy4/cpuinfo_max_freq', '5500000\n')
    write('/sys/devices/system/cpu/cpufreq/policy8/cpuinfo_max_freq', '9999999999999999999999999\n')
    write('/sys/devices/system/cpu/cpufreq/not-a-policy/cpuinfo_max_freq', '9900000\n')
    assert int(run('freq', root)) == 5500000000

    proc = root / 'proc'
    write('/proc/99/stat', '99 (python) S 98 0 0\n')
    write('/proc/98/stat', '98 (bash) S 97 0 0\n')
    write('/proc/97/stat', '97 (konsole) S 1 0 0\n')
    env = dict(os.environ, SHELL='/bin/zsh', BASH_VERSION='5.3', KONSOLE_VERSION='260803')
    for k in ('TERM_PROGRAM', 'TERM_PROGRAM_VERSION', 'KITTY_PID', 'ZSH_VERSION'):
        env.pop(k, None)
    assert json.loads(run('session', proc, '99', env=env)) == ['bash', '5.3', 'Konsole', '26.08.3']
    write('/proc/98/stat', '98 (fish) S 97 0 0\n')
    write('/proc/97/stat', '97 (alacritty) S 1 0 0\n')
    env['FISH_VERSION'] = '4.0'
    assert json.loads(run('session', proc, '99', env=env)) == ['fish', '4.0', 'Alacritty', '']
    env.update(TERM_PROGRAM='WezTerm', TERM_PROGRAM_VERSION='20260101')
    assert json.loads(run('session', proc, '999', env=env))[2:] == ['WezTerm', '20260101']
    env['TERM_PROGRAM'] = 'Fake\x1b]0;bad\x07\nTerminal'
    result = json.loads(run('session', proc, '999', env=env))
    assert '\x1b' not in result[2] and '\n' not in result[2]
    write('/proc/99/stat', '99 (broken) S 99 0 0\n')
    assert json.loads(run('session', proc, '99', env=env))[0] == 'zsh'

print('stats: native packages, cache invalidation/WAL, Flatpak refs, host fallback, CPU frequency and shell/terminal passed')
