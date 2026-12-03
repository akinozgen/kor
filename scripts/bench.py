#!/usr/bin/env python3

import argparse
import errno
import fcntl
import hashlib
import json
import os
import pathlib
import platform
import pty
import statistics
import struct
import termios
import time

p = argparse.ArgumentParser()
p.add_argument('binary', nargs='?', default='./kor')
p.add_argument('--runs', type=int, default=1000)
p.add_argument('--warmup', type=int, default=50)
p.add_argument('--output', default='bench-results.json')
p.add_argument('--build-label', default='unspecified')
args = p.parse_args()
if args.runs < 20 or args.warmup < 0:
    p.error('use at least 20 runs and nonnegative warmup')
binary = str(pathlib.Path(args.binary).resolve())
env = dict(os.environ, TERM='xterm-256color', COLORTERM='truecolor', LANG='C.UTF-8')
null = os.open('/dev/null', os.O_RDWR)

def sample(argv, terminal=False):
    if terminal:
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 40, 110, 0, 0))
        actions = [(os.POSIX_SPAWN_DUP2, null, 0), (os.POSIX_SPAWN_DUP2, slave, 1),
                   (os.POSIX_SPAWN_DUP2, null, 2), (os.POSIX_SPAWN_CLOSE, master), (os.POSIX_SPAWN_CLOSE, slave)]
    else:
        actions = [(os.POSIX_SPAWN_DUP2, null, i) for i in (0, 1, 2)]
    start = time.perf_counter_ns()
    pid = os.posix_spawn(binary, [binary, *argv], env, file_actions=actions)
    if terminal:
        os.close(slave)
        while True:
            try:
                if not os.read(master, 65536):
                    break
            except OSError as e:
                if e.errno != errno.EIO:
                    raise
                break
    _, status = os.waitpid(pid, 0)
    elapsed = (time.perf_counter_ns() - start) / 1e6
    if terminal:
        os.close(master)
    if status:
        raise RuntimeError(f'child failed: {status}')
    return elapsed

results = {}
for name, argv, terminal in [
    ('json_devnull', ['--json'], False),
    ('full_devnull', ['--color', 'always', '--width', '110'], False),
    ('full_pty', [], True),
]:
    first = sample(argv, terminal)
    for _ in range(args.warmup):
        sample(argv, terminal)
    values = [sample(argv, terminal) for _ in range(args.runs)]
    ordered = sorted(values)
    result = dict(first_observed_ms=first, p50_ms=statistics.median(values),
                  p95_ms=ordered[int((len(ordered) - 1) * .95)], min_ms=min(values),
                  max_ms=max(values), samples_ms=values)
    results[name] = result
    print(f'{name:15s} p50={result["p50_ms"]:.3f} ms  p95={result["p95_ms"]:.3f} ms')
os.close(null)
report = dict(binary=binary, binary_bytes=os.stat(binary).st_size, kernel=platform.release(),
              machine=platform.machine(), runs=args.runs, warmup=args.warmup,
              binary_sha256=hashlib.sha256(pathlib.Path(binary).read_bytes()).hexdigest(),
              build_label=args.build_label, measured_utc=time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime()),
              method='os.posix_spawn + waitpid; no shell; launcher overhead included; PTY drain, not physical terminal painting',
              results=results)
pathlib.Path(args.output).write_text(json.dumps(report, indent=2) + '\n')
print(f'Raw samples: {args.output}')
