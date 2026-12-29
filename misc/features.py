#!/usr/bin/env python3
#
# What each image of a build supports, read from the build output, and the
# files of a release made from it.
#
#   misc/features.py board <board> <image.img> --out <file.json>
#       After build.sh --release Release: reads workspace/Build/<PLATFORM>
#       (the modules in FVMAIN.Fv, the FixedAtBuild PCD values, the ACPI
#       tables, the compiled setup forms).  Fails when the image lacks what
#       the Windows drivers need: the GPU and the video decoder, and the NPU
#       on a board tests/fwcheck/config.toml lists in [npu.on].
#
#   misc/features.py release --tag <tag> --kind Release|CI --boards <JSON list>
#                            --out <dir> <input directory>
#       Takes every <board>.features.json under the input with its image and
#       writes into <dir>: <board>_UEFI_<kind>_<tag>.img, for the TaishanPi 4M
#       also the image without its first 34 sectors, FEATURES.json, the font's
#       licence and SHA256SUMS.txt; next to <dir>, notes.md.  A board of the
#       list without an image is in FEATURES.json as failed and in notes.md.
#       Fails when no board has one.
#
#   misc/features.py selftest
#
# FEATURES.json has the format of edk2-rk3576 (its docs/dev/features-json.md),
# which Maskrom Studio reads.  Its script knows how to read a firmware volume
# and setup forms; it is fetched at a fixed commit.  Only the TaishanPi 4M
# has the "settings" part: the tools change settings on that board alone, and
# it is 100 KB per board.
#
# SPDX-License-Identifier: BSD-2-Clause-Patent

import argparse
import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import tomllib
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
READER = ('9191f4ced788f5154e6760302bff582dec497785', 'bdcba3eca99a8336025f371a1052b5e62efcd43088f4b5d39c6f5f339eba96cd')
READER_URL = 'https://raw.githubusercontent.com/gahingwoo/edk2-rk3576/%s/scripts/features.py'

# The names Maskrom Studio has for these boards; the others go by configs/.
NAMES = {'tspi-4m': 'tspi4m', 'orangepi-5pro': 'opi5pro'}
FULL = 'tspi-4m'            # the board with settings, a partial image and Debug images
PARTIAL_SECTORS = 34        # the partition table

# Variables RK3588Dxe makes from PCDs, without a form of their own.
FORMSET = '10f41c33-a468-42cd-85ee-7043213f73a3'
MADE_VARIABLES = ('BootStyle', 'DefaultBootOs', 'OsPickerTimeout')

HDMI, DSI = 0x800 | 0x1000, 0x20 | 0x40     # VOP_OUTPUT_IF_* (RockchipDisplay.h)
FAN_MODES = {0: 'always-on', 1: 'balanced', 2: 'performance', 3: 'quiet', 4: 'off'}
ACPI_TABLES = {'gpu': b'RKGPU   ', 'videoDecoder': b'RKVDEC  ', 'npu': b'RKNPU   '}   # OEM table IDs of the SSDTs


def die(msg):
    print(f'features.py: {msg}', file=sys.stderr)
    sys.exit(1)


def sha256(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def reader():
    """edk2-rk3576's scripts/features.py as a module."""
    commit, want = READER
    for n in range(4):
        try:
            with urllib.request.urlopen(READER_URL % commit, timeout=30) as r:
                text = r.read()
            break
        except OSError as e:
            if n == 3:
                die(f'{READER_URL % commit}: {e}')
            time.sleep(5 * (n + 1))
    if hashlib.sha256(text).hexdigest() != want:
        die(f'{READER_URL % commit} is not the file it was')
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, 'edk2_rk3576_features.py')
        with open(p, 'wb') as f:
            f.write(text)
        spec = importlib.util.spec_from_file_location('edk2_rk3576_features', p)
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
    return m


def settings(r, arch_dir, modules, pcds):
    """The setup options, with the variables RK3588Dxe makes itself."""
    made = {i: {'name': n, 'guid': FORMSET, 'attributes': 7, 'size': 1} for i, n in enumerate(MADE_VARIABLES, 1)}
    formset = {'guid': FORMSET, 'title': None, 'setup': False, 'frontPage': False}
    plain = r.forms_settings
    r.forms_settings = lambda compiled, p: plain(compiled + [('RK3588Dxe', b'', (formset, made, {}, [], []))], p)
    options, omitted = r.hii_settings(arch_dir, modules, pcds)
    return {'schema': r.SETTINGS_SCHEMA, 'options': options, 'omitted': omitted}


def read_features(modules, pcds, fvmain, image):
    """The features of one image."""
    pcd = lambda n: pcds.get(n, 0)
    on_off = lambda v: 'on' if v else 'off'
    connectors = pcd('PcdDisplayConnectors') or b''
    outputs = 0
    for i in range(0, len(connectors), 4):
        outputs |= int.from_bytes(connectors[i:i + 4], 'little')
    tables = pcd('PcdConfigTableModeDefault')
    acpi = 'AcpiTables' in modules and 'AcpiPlatformDxe' in modules
    tag = b'ArmbianOnce/1' in image

    def option(key, name):
        """An SSDT that a setup option installs."""
        built = acpi and bool(pcd(f'Pcd{name}Supported')) and ACPI_TABLES[key] in fvmain
        return {'built': built, **({'default': on_off(pcd(f'Pcd{name}Default'))} if built else {})}

    npu = option('npu', 'AcpiNpu')
    if npu['built']:
        npu['defaultMHz'] = 1000 if pcd('PcdAcpiNpuClockSupported') and pcd('PcdAcpiNpuClockDefault') else 750
    f = {
        'windows': {'built': acpi and bool(tables & 1), 'acpiTables': 'AcpiTables' in modules,
                    'configTableDefault': {1: 'acpi', 2: 'fdt', 3: 'acpi+fdt'}.get(tables, tables)},
        'gpu': option('gpu', 'AcpiGpu'),
        'videoDecoder': option('videoDecoder', 'AcpiVdec'),
        'npu': npu,
        'armbianOnce': {'built': 'ArmbianOnce' in modules and tag, 'uefiApp': 'ArmbianOnce' in modules,
                        'splTagInImage': tag, 'requestOn': 'sd' if pcd('PcdArmbianOnceRequestOnSd') else 'emmc'},
        'hdmi': {'built': 'DwHdmiQpLib' in modules and bool(outputs & HDMI)},
        'dsi': {'built': 'DwMipiDsi2Lib' in modules and bool(outputs & DSI)},
        'usbcDp': {'built': bool(pcd('PcdUsbcDpSupported')), 'default': on_off(pcd('PcdUsbcDpDefault'))},
        'cpuIdle': {'built': False},
        'fanControl': {'built': bool(pcd('PcdAcpiFanControlSupported')), 'default': FAN_MODES.get(pcd('PcdAcpiFanControlDefault'))},
        'networkBoot': {'built': 'UefiPxeBcDxe' in modules,
                        'default': on_off(pcd('PcdNetworkStackEnabledDefault') and pcd('PcdNetworkStackPxeBootEnabledDefault'))},
        'httpBoot': {'built': 'HttpBootDxe' in modules,
                     'default': on_off(pcd('PcdNetworkStackEnabledDefault') and pcd('PcdNetworkStackHttpBootEnabledDefault'))},
        'secureBoot': {'built': 'SecureBootConfigDxe' in modules},
    }
    for v in f.values():
        if not v['built']:
            v.pop('default', None)
    return f


def lacking(features, npu):
    """What the Windows drivers need and the image does not have, switched on."""
    want = ['gpu', 'videoDecoder'] + (['npu'] if npu else [])
    out = [k for k in want if features[k].get('default') != 'on'] + ([] if features['windows']['built'] else ['windows'])
    return out + (['npu, which config.toml has under [npu.off]'] if not npu and features['npu']['built'] else [])


def fwcheck_config():
    with open(os.path.join(ROOT, 'tests', 'fwcheck', 'config.toml'), 'rb') as f:
        return tomllib.load(f)


def board(args):
    r = reader()
    conf = r.read_conf(os.path.join(ROOT, 'configs', args.board + '.conf'))
    build = args.build or os.path.join(ROOT, 'workspace', 'Build', conf['PLATFORM_NAME'], 'RELEASE_GCC')
    fv = lambda n: os.path.join(build, 'FV', n)
    names = r.guid_names(fv('Guid.xref'))
    modules = {names.get(g, g) for g in r.fv_files(fv('FVMAIN.Fv'))}
    arch_dir = os.path.join(build, 'AARCH64')
    pcds = r.fixed_pcds(arch_dir, modules)
    with open(fv('FVMAIN.Fv'), 'rb') as f:
        fvmain = f.read()
    with open(args.image, 'rb') as f:
        image = f.read()
    if not r.find_image_fv(args.image, open(fv('BL33_AP_UEFI.Fv'), 'rb').read()):
        die(f'{args.image} does not contain the firmware volume of {build}')
    if args.version.encode('utf-16-le') not in fvmain:
        die(f'the firmware does not have the version {args.version}')

    features = read_features(modules, pcds, fvmain, image)
    commit = subprocess.run(['git', '-C', ROOT, 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip()
    entry = {'firmwareVersion': args.version}
    if args.board == FULL:
        entry['bootMedium'] = 'emmc'
    tag = features['armbianOnce']['splTagInImage']
    entry['spl'] = {'built': tag, 'armbianOnce': tag, 'armbianOnceSdRequest': False}
    entry['features'] = features
    if args.board == FULL:
        entry['settings'] = settings(r, arch_dir, modules, pcds)
    doc = {'board': args.board, 'commit': commit, 'image': os.path.basename(args.image), 'sha256': sha256(args.image), 'entry': entry}
    with open(args.out, 'w', encoding='utf-8') as f:
        json.dump(doc, f, indent=1, ensure_ascii=False)
        f.write('\n')
    print(f'{args.board}: ' + ', '.join(k + (f' ({v["default"]})' if 'default' in v else '') for k, v in features.items() if v['built']))
    bad = lacking(features, args.board in fwcheck_config()['npu']['on'])
    if bad:
        die(f'{args.board}: the image is wrong about {", ".join(bad)}')


def cell(features, key):
    v = features[key]
    if not v['built']:
        return 'no'
    clock = {750: ', 750 MHz', 1000: ', 1 GHz'}.get(v.get('defaultMHz'), '')
    return 'yes' + (clock if v.get('default') == 'on' else ', off by default')


def notes(entries, names, failed):
    """The table of the release notes: names is {board: image}."""
    out = ['| Board | File | GPU | Video decoder | NPU |', '|---|---|---|---|---|']
    for b in sorted([*names, *failed]):
        if b in failed:
            out.append(f'| {b} | **the build failed** | | | |')
        else:
            f = entries[b]['features']
            out.append(f'| {b} | `{names[b]}` | {cell(f, "gpu")} | {cell(f, "videoDecoder")} | {cell(f, "npu")} |')
    return '\n'.join(out) + '\n'


def release(args):
    found = {}
    for d, _, files in os.walk(args.input):
        for x in files:
            p = os.path.join(d, x)
            if x.endswith('.features.json'):
                doc = json.load(open(p, encoding='utf-8'))
                if doc['board'] in found:
                    die(f'two of {doc["board"]}')
                found[doc['board']] = doc
    images = {os.path.basename(p): p for d, _, files in os.walk(args.input) for x in files if (p := os.path.join(d, x)).endswith('.img')}
    boards = json.loads(args.boards)
    if set(found) - set(boards):
        die(f'nobody asked for {sorted(set(found) - set(boards))}')
    failed = sorted(set(boards) - set(found))
    if not found:
        die('no board has an image')
    if len({d['commit'] for d in found.values()}) != 1:
        die('the boards were built from different commits')
    os.makedirs(args.out)
    entries, names = {}, {}
    for b, doc in sorted(found.items()):
        src = images.get(doc['image'])
        if not src or sha256(src) != doc['sha256']:
            die(f'{b}: {doc["image"]} is not there, or not the image that was looked at')
        names[b] = f'{b}_UEFI_{args.kind}_{args.tag}.img'
        entry = entries[b] = doc['entry']
        shutil.copyfile(src, os.path.join(args.out, names[b]))
        files = [names[b]]
        if b == FULL:
            files.insert(0, partial(os.path.join(args.out, names[b])))
            if args.kind == 'Release':
                debug = [p for n, p in images.items() if n.startswith(f'{b}_UEFI_Debug_')]
                if len(debug) != 1:
                    die(f'{b}: no Debug image')
                name = os.path.join(args.out, f'{b}_UEFI_Debug_{args.tag}.img')
                shutil.copyfile(debug[0], name)
                partial(name)
        medium = {'medium': entry['bootMedium']} if 'bootMedium' in entry else {}
        entry['images'] = [{'file': n, **medium, 'size': os.path.getsize(p), 'sha256': sha256(p)}
                           for n in files for p in [os.path.join(args.out, n)]]
    doc = {'schema': 1, 'tag': 'ci' if args.kind == 'CI' else args.tag, 'assetVersion': args.tag,
           'commit': next(iter(found.values()))['commit'], 'boards': {NAMES.get(b, b): e for b, e in entries.items()}}
    if failed:
        doc['failed'] = failed
    with open(os.path.join(args.out, 'FEATURES.json'), 'w', encoding='utf-8') as f:
        json.dump(doc, f, indent=2, ensure_ascii=False)
        f.write('\n')
    if FULL in found:       # its Chinese menus have a font
        shutil.copyfile(args.font_licence, os.path.join(args.out, 'OFL-1.1.txt'))
    with open(os.path.join(args.out, 'SHA256SUMS.txt'), 'w', encoding='utf-8') as f:
        f.writelines(f'{sha256(os.path.join(args.out, n))}  {n}\n' for n in sorted(os.listdir(args.out)) if n != 'SHA256SUMS.txt')
    text = notes(entries, names, failed)
    with open(os.path.join(os.path.dirname(os.path.abspath(args.out)), 'notes.md'), 'w', encoding='utf-8') as f:
        f.write(text)
    print(text)
    for b in failed:
        print(f'::error::{b} has no image: its build failed')


def partial(path):
    """The image without its partition table; returns the file's name."""
    out = path[:-4] + f'-from-lba{PARTIAL_SECTORS}.img'
    with open(path, 'rb') as f, open(out, 'wb') as g:
        f.seek(PARTIAL_SECTORS * 512)
        shutil.copyfileobj(f, g)
    return os.path.basename(out)


def selftest():
    """The rules of an image, and a release from made-up ones."""
    modules = {'AcpiTables', 'AcpiPlatformDxe', 'DwHdmiQpLib', 'DwMipiDsi2Lib', 'UefiPxeBcDxe'}
    pcds = {'PcdConfigTableModeDefault': 3, 'PcdDisplayConnectors': (0x800).to_bytes(4, 'little')}
    for n in ('AcpiGpu', 'AcpiVdec', 'AcpiNpu'):
        pcds |= {f'Pcd{n}Supported': 1, f'Pcd{n}Default': 1}
    fv = b''.join(ACPI_TABLES.values())
    look = lambda p={}, t=fv, npu=True: lacking(read_features(modules, pcds | p, t, b''), npu)
    good = read_features(modules, pcds, fv, b'')
    assert good['hdmi']['built'] and not good['dsi']['built'] and not good['armbianOnce']['built']
    assert not look() and look(npu=False)
    assert cell(good, 'npu') == 'yes, 750 MHz' and cell(good, 'gpu') == 'yes'
    assert not look({'PcdAcpiNpuSupported': 0}, npu=False)
    assert look({'PcdAcpiGpuDefault': 0}) == ['gpu'] and look({'PcdAcpiVdecSupported': 0}) == ['videoDecoder']
    assert look(t=b'RKGPU   ') == ['videoDecoder', 'npu'] and look({'PcdConfigTableModeDefault': 2}) == ['windows']

    with tempfile.TemporaryDirectory() as d:
        inp = os.path.join(d, 'in')
        for b in ('tspi-4m', 'rock-5b'):
            os.makedirs(os.path.join(inp, b))
            for kind in ('Release', 'Debug'):
                with open(os.path.join(inp, b, f'{b}_UEFI_{kind}_abc.img'), 'wb') as f:
                    f.write((kind + b).encode() * 4096)
            image = os.path.join(inp, b, f'{b}_UEFI_Release_abc.img')
            with open(os.path.join(inp, b, f'{b}.features.json'), 'w') as f:
                json.dump({'board': b, 'commit': 'c', 'image': os.path.basename(image), 'sha256': sha256(image),
                           'entry': {'features': good} | ({'bootMedium': 'emmc'} if b == FULL else {})}, f)
        sys.stdout, out = open(os.devnull, 'w'), sys.stdout
        try:
            for kind, extra in (('CI', set()), ('Release', {'tspi-4m_UEFI_Debug_v9.img', 'tspi-4m_UEFI_Debug_v9-from-lba34.img'})):
                o = os.path.join(d, kind)
                release(argparse.Namespace(input=inp, boards='["rock-5b", "tspi-4m", "edge2"]', out=o, kind=kind, tag='v9',
                                           font_licence=os.path.join(inp, 'rock-5b', 'rock-5b.features.json')))
                assert set(os.listdir(o)) == extra | {f'rock-5b_UEFI_{kind}_v9.img', f'tspi-4m_UEFI_{kind}_v9.img',
                                                      f'tspi-4m_UEFI_{kind}_v9-from-lba34.img', 'FEATURES.json', 'SHA256SUMS.txt', 'OFL-1.1.txt'}
                doc = json.load(open(os.path.join(o, 'FEATURES.json')))
                assert set(doc['boards']) == {'tspi4m', 'rock-5b'} and doc['failed'] == ['edge2']
                assert os.path.getsize(os.path.join(o, f'tspi-4m_UEFI_{kind}_v9.img')) - os.path.getsize(os.path.join(o, f'tspi-4m_UEFI_{kind}_v9-from-lba34.img')) == 34 * 512
                assert '| edge2 | **the build failed**' in open(os.path.join(d, 'notes.md')).read()
        finally:
            sys.stdout.close()
            sys.stdout = out
    print('ok')


def main():
    ap = argparse.ArgumentParser(description='What the images of a build support, and the files of a release.')
    sub = ap.add_subparsers(dest='cmd', required=True)
    b = sub.add_parser('board')
    b.add_argument('board')
    b.add_argument('image')
    b.add_argument('--version', required=True, help='the version the firmware shows')
    b.add_argument('--out', required=True)
    b.add_argument('--build', help='the build folder with FV and AARCH64')
    r = sub.add_parser('release')
    r.add_argument('--tag', required=True)
    r.add_argument('--kind', choices=('Release', 'CI'), required=True)
    r.add_argument('--boards', required=True, help='JSON list of the boards that were to be built')
    r.add_argument('--out', required=True)
    r.add_argument('--font-licence', default=os.path.join(ROOT, 'edk2-extras/ExtrasPkg/Drivers/ZhHansFontDxe/OFL-1.1.txt'))
    r.add_argument('input')
    sub.add_parser('selftest')
    a = ap.parse_args()
    selftest() if a.cmd == 'selftest' else {'board': board, 'release': release}[a.cmd](a)


if __name__ == '__main__':
    main()
