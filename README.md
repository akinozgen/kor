# kor

A fast fetch command for Linux, written in C. Shows your OS, CPU, GPU, RAM,
disk usage and desktop theme alongside an ASCII logo.

![kor](docs/preview.png)

## Install

You'll need a C compiler, Make and Python 3 to build it.

```sh
git clone https://github.com/akinozgen/kor.git
cd kor
make
make install
kor
```

Installs to `~/.local/bin`. For a different location, use
`make PREFIX=/your/path install`.

## Usage

```sh
kor
kor --compact
kor --palette ice
kor --logo arch
kor --disk /home
kor --json
kor --help
```

Pick a palette: `ember`, `ice`, `violet` or `mono`.

The logo follows your distro and shrinks to fit smaller terminals. There are
534 logos to choose from; run `kor --list-logos` to see them. No special font needed.

Use `--color never` to turn off colors, or `--ascii` for plain ASCII characters.
Output is simplified when piped to another command or saved to a file.

Tested on Fedora with KDE, Wayland and NVIDIA. KDE and GTK theme details come
from your config files, so they may differ from what an individual app uses.

## Development

```sh
make check
make sanitize
python3 scripts/bench.py
```

## License

MIT. ASCII logos come from [Fastfetch](https://github.com/fastfetch-cli/fastfetch).
GPU names use the [PCI ID Repository](https://pci-ids.ucw.cz/).
See [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES) or run `kor --credits` for their licenses.
