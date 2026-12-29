#!/usr/bin/env python3
# boards.py - does the image of every board have what our Windows drivers
# need, switched on? Reads the sources, takes a second; what ends up in a
# built image is checked by misc/features.py.
#
#   boards.py check     every board of configs/, and the tables below (CI)
#   boards.py update    write the table of boards into README.md and
#                       docs/boards.zh-CN.md again
#   boards.py table     print it
#
# What it finds:
#   - a board of configs/ that config.toml does not name
#   - the GPU, the video decoder or the NPU not described, or off by default
#   - "Config Table Mode" without ACPI by default
#   - another default NPU clock than config.toml says
#   - a supply below what the drivers need, or above what device trees allow
#   - an NPU regulator that config.toml, [npu], does not confirm, whose bus has
#     no pins in I2cIomux(), or I2C lists that do not line up
#
# SPDX-License-Identifier: BSD-2-Clause-Patent

import glob
import os
import re
import sys
import tomllib

import acpi

HERE = os.path.dirname(os.path.abspath(__file__))
MARK = '<!-- boards -->', '<!-- /boards -->'
NPU_ADDRESS = 0x42
SCMI_CLK_NPU = 6
# (scl, sda) of the RK3588's pin groups, rk3588-base-pinctrl.dtsi; the ones
# the boards in [npu.on] use.
NPU_PINS = {1: ('PD4', 'PD5'), 2: ('PB7', 'PC0')}      # i2c1m2, i2c2m0: GPIO0, function 9

TEXT = {
    'en': {
        'head': '| Board | Image | GPU | Video decoder | NPU |',
        'yes': 'yes', 'no': 'no', 'clock': ('yes, 750 MHz', 'yes, 1 GHz'),
        'no-dts': 'mainline Linux has no device tree of this board',
        'no-regulator': 'its device tree in mainline Linux does not name the NPU\'s regulator',
        'no-pins': 'the firmware does not set the pins of the I2C bus the NPU\'s regulator is on',
    },
    'zh': {
        'head': '| 板子 | 固件名 | GPU | 视频解码 | NPU |',
        'yes': '有', 'no': '无', 'clock': ('有，750 MHz', '有，1 GHz'),
        'no-dts': '主线 Linux 没有这块板子的设备树',
        'no-regulator': '它在主线 Linux 的设备树里没有写 NPU 的供电芯片',
        'no-pins': '固件没有设置 NPU 供电芯片所在 I2C 总线的引脚',
    },
}


def array(dsc, name):
    """The numbers of a { ... } PCD, the last value the .dsc gives it."""
    v = [f[0] for s, _, n, f in dsc.pcds if n == name and s.startswith('pcdsfixedatbuild')]
    if not v:
        return []
    return [{'TRUE': 1, 'FALSE': 0}.get(x.strip().upper()) if x.strip().upper() in ('TRUE', 'FALSE') else int(x, 0)
            for x in v[-1].strip('{} ').split(',') if x.strip()]


def string(dsc, name):
    v = [f[0] for _, _, n, f in dsc.pcds if n == name]
    return v[-1].strip('"') if v else ''


def without_comments(text):
    return re.sub(r'//[^\n]*', '', re.sub(r'/\*.*?\*/', '', text, flags=re.S))


def platform_lib(board):
    """The text of the board's RockchipPlatformLib.c."""
    with open(os.path.join(os.path.dirname(board.dir), 'Library', 'RockchipPlatformLib', 'RockchipPlatformLib.c'), encoding='utf-8') as f:
        return without_comments(f.read())


def supply(lib, buck):
    m = re.findall(r'RK8XX_VOLTAGE_INIT\s*\(\s*MASTER_' + buck + r'\s*,\s*(\d+)\s*\)', lib)
    return int(m[0]) if len(m) == 1 else None


def bus_pins(lib, bus):
    """The GPIO0 pins I2cIomux() gives this bus, function 9: ['PD4', 'PD5']."""
    m = re.search(r'\bI2cIomux\s*\(.*?\n\}', lib, re.S)
    case = re.search(rf'case {bus}\s*:(.*?)break\s*;', m[0], re.S) if m else None
    return re.findall(r'GpioPinSetFunction\s*\(\s*0\s*,\s*GPIO_PIN_(P\w\d)\s*,\s*9\s*\)', case[1]) if case else []


def npu(name, b, lib, cfg):
    """Problems with the board's NPU, against config.toml."""
    want = cfg['npu']['on'].get(name)
    on = bool(b.pcds.get('PcdAcpiNpuSupported'))
    if name in cfg['npu']['off']:
        if want or on:
            yield 'has the NPU on, and config.toml lists it in [npu.off]'
        return
    if not want:
        yield 'is in neither [npu.on] nor [npu.off] of config.toml'
        return
    if not on:
        yield 'has no NPU (PcdAcpiNpuSupported), and config.toml lists it in [npu.on]'
        return
    if b.pcds.get('PcdAcpiNpuDefault') != 1:
        yield 'has the NPU off by default (PcdAcpiNpuDefault)'
    clock = b.pcds.get('PcdAcpiNpuClockDefault') if b.pcds.get('PcdAcpiNpuClockSupported') else None
    if clock != (want.get('clock') == 1000):
        yield f'has another default for "NPU Clock" than {want.get("clock", 750)} MHz (PcdAcpiNpuClockDefault), or not the option'
    regulators = list(zip(*(array(b.dsc, 'PcdRk860xRegulator' + x) for x in ('Tags', 'Buses', 'Addresses'))))
    if [r for r in regulators if r[0] == SCMI_CLK_NPU] != [(SCMI_CLK_NPU, want['bus'], NPU_ADDRESS)]:
        yield f'has another NPU regulator than {want["dts"]}: I2C{want["bus"]}, 0x{NPU_ADDRESS:x}'
    slaves = list(zip(array(b.dsc, 'PcdI2cSlaveBuses'), array(b.dsc, 'PcdI2cSlaveAddresses')))
    if (want['bus'], NPU_ADDRESS) not in slaves:
        yield 'does not list the NPU regulator in PcdI2cSlaveBuses and PcdI2cSlaveAddresses'
    if sorted(bus_pins(lib, want['bus'])) != sorted(NPU_PINS[want['bus']]):
        yield f'does not set the pins of I2C{want["bus"]} in I2cIomux(): {", ".join(NPU_PINS[want["bus"]])}'


def problems(name, b, lib, cfg):
    for what, pcd, table in (('GPU', 'PcdAcpiGpu', 'Gpu.asl'), ('video decoder', 'PcdAcpiVdec', 'Vdec.asl')):
        if not b.pcds.get(pcd + 'Supported') or table not in map(os.path.basename, b.sources):
            yield f'does not have the {what}: {pcd}Supported, and {table} in AcpiTables.inf'
        elif b.pcds.get(pcd + 'Default') != 1:
            yield f'has the {what} off by default ({pcd}Default)'
    if not b.pcds.get('PcdConfigTableModeDefault', 0) & 1:
        yield 'does not give the system ACPI tables by default (PcdConfigTableModeDefault)'
    for what, buck, key in (('GPU', 'BUCK1', 'gpu_uv'), ('video decoder', 'BUCK4', 'vdenc_uv')):
        uv, (low, high) = supply(lib, buck), cfg['windows'][key]
        if uv is None or not low <= uv <= high:
            yield f'sets the {what} supply (MASTER_{buck}) to {uv} uV, not {low} to {high}'
    size = {n: len(array(b.dsc, n)) for n in ('PcdI2cSlaveAddresses', 'PcdI2cSlaveBuses', 'PcdI2cSlaveBusesRuntimeSupport')}
    if len(set(size.values())) != 1:
        yield f'has I2C lists of different lengths: {size}'
    size = {n: len(array(b.dsc, 'PcdRk860xRegulator' + n)) for n in ('Addresses', 'Buses', 'Tags')}
    if len(set(size.values())) != 1:
        yield f'has PcdRk860xRegulator lists of different lengths: {size}'
    yield from npu(name, b, lib, cfg)


def read_boards(cfg, top):
    """{name of configs/<name>.conf: Board}, and the problems of the lists."""
    named = cfg['boards'] | cfg.get('more_boards', {})
    confs, wrong = {}, []
    for c in sorted(glob.glob(os.path.join(top, 'configs', '*.conf'))):
        m = re.search(r'^DSC_FILE=(\S+)', open(c, encoding='utf-8').read(), re.M)
        if m:
            confs[os.path.basename(c)[:-5]] = m[1]
    wrong += [f'{n}: config.toml has it at another place than configs/{n}.conf, or not at all'
              for n in confs if named.get(n) != confs[n]]
    wrong += [f'{n}: in config.toml, but there is no configs/{n}.conf' for n in named if n not in confs]
    known = [n for n in confs if n in named]
    return {n: acpi.Board(n, cfg, top, os.path.join(top, 'edk2')) for n in known}, wrong


def table(boards, cfg, lang):
    t = TEXT[lang]
    why = [w for w in ('no-dts', 'no-regulator', 'no-pins') if w in cfg['npu']['off'].values()]
    out = [t['head'], '| --- | --- | --- | --- | --- |']
    rows = []
    for n, b in boards.items():
        vendor, name = string(b.dsc, 'PcdPlatformVendorName'), string(b.dsc, 'PcdPlatformName')
        title = name if name.startswith(vendor) else f'{vendor} {name}'
        cell = lambda pcd: t['yes'] if b.pcds.get(pcd) else t['no']
        npu_cell = t['clock'][b.pcds.get('PcdAcpiNpuClockDefault', 0)] if b.pcds.get('PcdAcpiNpuSupported') \
            else f'{t["no"]} ({why.index(cfg["npu"]["off"][n]) + 1})'
        rows.append((title.lower(), f'| {title} | `{n}` | {cell("PcdAcpiGpuSupported")} | {cell("PcdAcpiVdecSupported")} '
                                    f'| {npu_cell} |'))
    out += [r for _, r in sorted(rows)] + ['']
    return '\n'.join(out + [f'{i}. {t[w][0].upper() + t[w][1:]}' for i, w in enumerate(why, 1)]) + '\n'


def pages(boards, cfg, top, write):
    for path, lang in (('README.md', 'en'), ('docs/boards.zh-CN.md', 'zh')):
        with open(os.path.join(top, path), encoding='utf-8') as f:
            text = f.read()
        if text.count(MARK[0]) != 1 or text.count(MARK[1]) != 1:
            yield f'{path}: no place for the table of boards ({MARK[0]})'
            continue
        a, b = text.index(MARK[0]) + len(MARK[0]), text.index(MARK[1])
        new = f'{text[:a]}\n{table(boards, cfg, lang)}{text[b:]}'
        if write:
            with open(os.path.join(top, path), 'w', encoding='utf-8') as f:
                f.write(new)
        elif new != text:
            yield f'{path}: the table of boards is not what the sources say; run tests/fwcheck/boards.py update'


def selftest(cfg, boards):
    """A board that lacks something has to be found."""
    b, lib = boards['rock-5b'], platform_lib(boards['rock-5b'])
    good, src = dict(b.pcds), list(b.sources)
    look = lambda name='rock-5b', text=lib: list(problems(name, b, text, cfg))
    assert not look(), look()
    for pcd, bad in (('PcdAcpiGpuSupported', 0), ('PcdAcpiGpuDefault', 0), ('PcdAcpiVdecSupported', 0), ('PcdAcpiVdecDefault', 0),
                     ('PcdAcpiNpuSupported', 0), ('PcdAcpiNpuDefault', 0), ('PcdAcpiNpuClockDefault', 1), ('PcdAcpiNpuClockSupported', 0), ('PcdConfigTableModeDefault', 2)):
        b.pcds[pcd] = bad
        assert len(look()) == 1, (pcd, look())
        b.pcds = dict(good)
    for asl in ('Gpu.asl', 'Vdec.asl'):
        b.sources = [s for s in src if not s.endswith('/' + asl)]
        assert len(look()) == 1, asl
        b.sources = src
    assert look(text=re.sub(r'(MASTER_BUCK1,\s*)750000', r'\g<1>700000', lib))
    assert look(text=lib.replace('GPIO_PIN_PD4, 9', 'GPIO_PIN_PD4, 3'))
    assert look('blade3') and look('orangepi-5') and look('a-new-board')


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in ('check', 'update', 'table'):
        sys.exit('usage: boards.py check|update|table')
    with open(os.path.join(HERE, 'config.toml'), 'rb') as f:
        cfg = tomllib.load(f)
    top = os.path.normpath(os.path.join(HERE, cfg['top']))
    boards, bad = read_boards(cfg, top)
    if sys.argv[1] == 'table':
        print(table(boards, cfg, 'en'), end='')
        return
    if sys.argv[1] == 'check':
        selftest(cfg, boards)
    for name, b in boards.items():
        bad += [f'{name} {p}' for p in problems(name, b, platform_lib(b), cfg)]
    if not bad:         # the table has no words for a board that is not right
        bad += pages(boards, cfg, top, sys.argv[1] == 'update')
    for p in bad:
        print(('::error::' if os.environ.get('CI') else 'ERROR ') + p)
    print(f'{len(boards)} boards, {len(bad)} problems')
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()
