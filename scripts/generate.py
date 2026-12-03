#!/usr/bin/env python3

import json
import pathlib
import re

ROOT = pathlib.Path(__file__).resolve().parents[1]

def cstr(s):
    result = '"'
    for b in s.encode():
        if b == 34:
            result += '\\"'
        elif b == 92:
            result += '\\\\'
        elif b == 10:
            result += '\\n'
        elif b == 63:
            result += '\\?'
        elif 32 <= b < 127:
            result += chr(b)
        else:
            result += f"\\{b:03o}"
    return result + '"'

def logos():
    data = json.loads((ROOT / "third_party/fastfetch/logos.json").read_text())
    metadata = {}
    ansi = {"BLACK":30, "RED":31, "GREEN":32, "YELLOW":33,
            "BLUE":34, "MAGENTA":35, "CYAN":36, "WHITE":37, "DEFAULT":39}
    ansi.update({"LIGHT_" + k: v + 60 for k, v in list(ansi.items()) if v != 39})
    for path, text in data.items():
        if not path.endswith(".inc"):
            continue
        for match in re.finditer(r"#ifdef FASTFETCH_DATATEXT_LOGO_\w+(.*?)#endif", text, re.S):
            body = match[1]
            key = re.search(r"\.lines\s*=\s*FASTFETCH_DATATEXT_LOGO_(\w+)", body)
            if not key:
                continue
            names_match = re.search(r"\.names\s*=\s*\{([^}]+)\}", body)
            names = re.findall(r'"([^"\n]+)"', names_match[1]) if names_match else []
            colors_match = re.search(r"\.colors\s*=\s*\{([^}]+)\}", body)
            colors = []
            if colors_match:
                colors = [ansi.get(x,39) for x in re.findall(r"FF_COLOR_FG_(\w+)", colors_match[1])]
            metadata.setdefault(key[1], (names, colors))
    out = ['static const Logo logos[] = {']
    count = 0
    for path, text in sorted(data.items()):
        if not path.endswith(".txt"):
            continue
        name = pathlib.PurePosixPath(path).stem
        aliases, colors = metadata.get(name.upper(), ([], [39]))
        colors = (colors + [39] * 9)[:9]
        out.append('    {' + ', '.join([cstr(name), cstr('|'.join(aliases)), cstr(text.rstrip('\n')),
                                      '{' + ','.join(map(str,colors)) + '}']) + '},')
        count += 1
    out.append('};\n')
    (ROOT / 'src/logos.inc').write_text('\n'.join(out))
    print(f'Generated {count} logos')

def pci():

    rows = {}
    vendor = None
    for line in (ROOT / 'third_party/pci/pci.ids').read_text().splitlines():
        m = re.match(r'^([0-9a-f]{4})  (.+)$', line)
        if m:
            vendor = int(m[1], 16)
        elif line and not line.startswith(('#', '\t')):
            vendor = None
        m = re.match(r'^\t([0-9a-f]{4})  (.+)$', line)
        if m and vendor is not None:
            rows[(vendor << 16) | int(m[1],16)] = m[2]
    strings, offsets, offset = [], [], 0
    for key, name in sorted(rows.items()):
        offsets.append(f'    {{0x{key:08x}u, {offset}u}},')
        strings.append(cstr(name + '\0'))
        offset += len(name.encode()) + 1
    out = ['static const char pci_names[] =', *strings, ';',
           'static const struct { uint32_t key, offset; } pci_devices[] = {', *offsets, '};\n']
    (ROOT / 'src/pci.inc').write_text('\n'.join(out))
    print(f'Generated {len(rows)} PCI names without pointer relocations')

if __name__ == '__main__':
    logos()
    pci()
    credits = '\n\n'.join((ROOT / p).read_text() for p in
                ['THIRD_PARTY_NOTICES', 'third_party/fastfetch/LICENSE', 'third_party/pci/LICENSE'])
    (ROOT / 'src/credits.inc').write_text('static const char credits_text[] =\n' + cstr(credits) + ';\n')
