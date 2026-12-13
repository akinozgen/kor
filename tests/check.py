#!/usr/bin/env python3

import json
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unicodedata

BIN = str(pathlib.Path(sys.argv[1]).resolve())
BASE = dict(os.environ, TERM="xterm-256color", LANG="C.UTF-8")
SGR = re.compile(r"\x1b\[[0-9;]*m")

def run(*args, env=None, ok=True):
    p = subprocess.run([BIN, *args], env=env or BASE, capture_output=True, timeout=10)
    if ok:
        assert p.returncode == 0, (args, p.returncode, p.stderr.decode(errors="replace"))
        assert not p.stderr, p.stderr
    else:
        assert p.returncode == 2, (args, p.returncode)
    return p.stdout.decode("utf-8")

def width(line):
    return sum(0 if unicodedata.combining(c) or c in "\u200b\u200c\u200d" else
               2 if unicodedata.east_asian_width(c) in "WF" else 1 for c in line)

data = json.loads(run("--json"))
assert data["kernel"] == os.uname().release
assert data["cpu"]["threads"] > 0
assert data["cpu"]["max_frequency_hz"] >= 0
assert data["cpu"]["observed_frequency_hz"] >= 0
assert isinstance(data["host_model"], str)
assert isinstance(data["shell"]["name"], str) and isinstance(data["terminal"]["name"], str)
assert all(isinstance(n, int) and n > 0 for n in data["packages"].values())
screen = run("--color", "never", "--width", "110", "--logo", "none")
assert all(re.search(r"^\s*" + label + r"\s+", screen, re.M) for label in ("Host", "Packages", "Shell", "Terminal"))
appearance = screen.split("APPEARANCE", 1)[1]
assert re.search(r"^\s*Theme\s+", appearance, re.M)
assert not re.search(r"^\s*(Colors|Style|GTK|GTK icon|Cursor)\s+", appearance, re.M)
assert 0 <= data["memory"]["used_bytes"] <= data["memory"]["total_bytes"]
vfs = os.statvfs("/")
assert data["disk"]["total_bytes"] == vfs.f_blocks * vfs.f_frsize
assert "\x1b" not in run()
assert "\x1b" not in run("--width", "100", env=dict(BASE, NO_COLOR="1"))
assert "\x1b[" in run("--width", "100", "--color", "always")
assert run("--width", "100", "--color", "always", "--ascii").isascii()
assert run("--width", "100", env=dict(BASE, LC_ALL="C")).isascii()
for n in (1, 8, 12, 24, 40, 60, 80, 96, 110, 160, 240):
    for mode in ((), ("--plain",), ("--compact",)):
        output = SGR.sub("", run("--width", str(n), "--color", "always", *mode))
        assert all(width(line) <= n for line in output.splitlines()), (n, mode, output)

logos = run("--list-logos").splitlines()
assert len(logos) > 500
for logo in logos:
    output = run("--logo", logo, "--width", "110", "--color", "never", "--ascii")
    assert output.isascii(), logo
    assert all(len(line) <= 110 for line in output.splitlines()), logo
assert "Permission is hereby granted" in run("--credits")
assert "Redistribution and use" in run("--credits")
for args in (("--width", "0"), ("--width", "999999999999999999999999"), ("--width", "1 kB"),
             ("--logo", "this-logo-does-not-exist"), ("--palette", "wat"), ("--color", "wat"),
             ("--width",), ("--wat",)):
    run(*args, ok=False)

with tempfile.TemporaryDirectory(prefix="kor-check-") as tmp:
    root = pathlib.Path(tmp)
    user, low, high = [root / name for name in ("user", "low", "high")]
    for path in (user, low, high):
        path.mkdir()
    (low / "kdeglobals").write_text("[General]\nColorScheme=Inherited\n[Icons]\nTheme=lower\n[KDE]\nwidgetStyle=kvantum\n")
    (high / "kdeglobals").write_text("[Icons]\nTheme=Higher\n")
    (user / "kdeglobals").write_text("[KDE]\nLookAndFeelPackage=MyTheme\n[Colors:Window]\nBackgroundNormal=1,2,3\n")
    env = dict(BASE, HOME=str(root), XDG_CONFIG_HOME=str(user),
               XDG_CONFIG_DIRS=f"{high}:{low}", XDG_CURRENT_DESKTOP="KDE")
    env.pop("GTK_THEME", None)
    a = json.loads(run("--json", env=env))["appearance"]
    assert a["theme"] == "MyTheme" and a["colors"] == "Inherited" and a["icons"] == "Higher", a
    assert a["inline_colors"] and a["style"] == "kvantum", a
    (user / "kdeglobals").write_text("[General]\nColorScheme=User\n[Icons]\nTheme[$d]=\n")
    a = json.loads(run("--json", env=env))["appearance"]
    assert a["colors"] == "User" and a["icons"] == "", a
    (low / "kdeglobals").write_text("[General]\nColorScheme[$i]=Locked\n")
    assert json.loads(run("--json", env=env))["appearance"]["colors"] == "Locked"
    (low / "kdeglobals").write_text("[General][$i]\nColorScheme=GroupLocked\n")
    assert json.loads(run("--json", env=env))["appearance"]["colors"] == "GroupLocked"
    hostile = dict(env, USER="ö\x1b]0;bad\x07\n界", GTK_THEME="Dark\x1b[31m\r\nTheme\u009b")
    raw = run("--json", env=hostile)
    obj = json.loads(raw)
    assert "\x1b" not in raw and "\u009b" not in raw
    assert "ö" in obj["user"] and "界" in obj["user"]
    output = SGR.sub("", run("--width", "24", "--color", "always", env=hostile))
    assert all(width(line) <= 24 for line in output.splitlines()), output
print(f"cli: {len(logos)} logos, widths, color, JSON, XDG precedence/locks and hostile text passed")
