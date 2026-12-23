#!/usr/bin/env python3
# changed.py - which boards does a pull request have to build?
#
#   changed.py <commit to compare with>      prints a JSON list of configs/
#
# A change in one board's folder builds that board, a change nothing is built
# from builds none, and everything else builds three that differ the most: the
# board tested here, an RK3588 and an RK3588S. A push to master and the
# nightly run build all of them.
#
# SPDX-License-Identifier: BSD-2-Clause-Patent

import glob
import json
import os
import re
import subprocess
import sys

SAMPLE = ['orangepi-5', 'rock-5b', 'tspi-4m']
# Nothing in a firmware image comes from these.
NOT_BUILT = re.compile(r'(tests|docs|images)/|.*\.md$|\.github/(?!workflows/build\.yml)|.*/HostTest/|\.gitignore$')


def boards(files, configs):
    """configs: {board: folder of its platform}"""
    out = set()
    for f in files:
        if NOT_BUILT.match(f):
            continue
        hit = [b for b, d in configs.items() if f.startswith(d + '/') or f == f'configs/{b}.conf']
        out.update(hit or SAMPLE)
    return sorted(out)


def read_configs():
    out = {}
    for c in glob.glob('configs/*.conf'):
        m = re.search(r'^DSC_FILE=(\S+)', open(c, encoding='utf-8').read(), re.M)
        if m:
            out[os.path.basename(c)[:-5]] = os.path.dirname(m[1])
    return out


def selftest():
    c = {'a': 'edk2-rockchip/Platform/V/A', 'b': 'edk2-rockchip/Platform/V/B'}
    assert boards(['edk2-rockchip/Platform/V/A/A.dsc'], c) == ['a']
    assert boards(['edk2-rockchip/Platform/V/A/A.dsc', 'configs/b.conf'], c) == ['a', 'b']
    assert boards(['README.md', 'tests/run.sh', '.github/workflows/nightly.yml'], c) == []
    assert boards(['edk2-rockchip/Silicon/x.c'], c) == SAMPLE
    assert boards(['edk2'], c) == SAMPLE
    assert boards([], c) == []


def main():
    selftest()
    os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    configs = read_configs()
    missing = set(SAMPLE) - set(configs)
    if missing:
        sys.exit(f'changed.py: no config for {missing}')
    if len(sys.argv) != 2:
        print(f'self-test passed, {len(configs)} boards')
        return
    r = subprocess.run(['git', 'diff', '--name-only', sys.argv[1] + '...HEAD'], capture_output=True, text=True, check=True)
    print(json.dumps(boards(r.stdout.split('\n')[:-1], configs)))


if __name__ == '__main__':
    main()
