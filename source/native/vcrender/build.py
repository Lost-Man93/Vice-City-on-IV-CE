#!/usr/bin/env python3
"""Cross-build the VCRender client/host of release build 2026.12.16 with Zig 0.15.2; never install."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess

ROOT = Path(__file__).resolve().parent
COMMON = ['-std=c++17', '-O2', '-fno-exceptions', '-fno-rtti', '-Wall', '-Wextra',
          '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-unused-function',
          '-Wno-cast-function-type', '-fno-strict-aliasing',
          '-Wno-dll-attribute-on-redeclaration']   # vc_upscale_wire.h declares the exports undecorated; the definitions export them
CLIENT = ['vcr_channel.cpp', 'vcr_present.cpp', 'vcr_util.cpp', 'vcr_resources.cpp',
          'vcr_device.cpp', 'vcr_window.cpp', 'vcr_d3d9.cpp', 'vcr_dxgi.cpp', 'vcr_budget.cpp',
          'vcr_interop.cpp', 'vcr_streamdiag.cpp', 'vcr_physpool.cpp', 'vcr_fgmenu.cpp']
EXPECTED = {'VCRender.asi': '3c162580d2dba8197e1deeda2a20a17d68c473bff3d54d25f7f6c7539e711607',
            'VCRenderHost.exe': '630bbb5867da72c710ccf6469b857f0ce60d5ec01907a9acc5787ae370231df6'}

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zig', default=os.environ.get('ZIG', 'zig'))
    parser.add_argument('--output', type=Path, default=ROOT / 'build')
    parser.add_argument('--check-release', action='store_true', help='Fail unless both binaries match the shipped release build 2026.12.16')
    parser.add_argument('--tests', action='store_true', help='Also compile allocator/diagnostic stand-in executables')
    args = parser.parse_args()
    zig = shutil.which(args.zig)
    if not zig:
        parser.error('Zig not found. Install Zig 0.15.2 and pass --zig or set ZIG.')
    version = subprocess.check_output([zig, 'version'], text=True).strip()
    if version != '0.15.2':
        parser.error('Expected Zig 0.15.2; found ' + version)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    commands = []
    def run(command):
        command = list(map(str, command)); commands.append(command)
        subprocess.run(command, check=True)
    objects = []
    for name in CLIENT:
        obj = output / (Path(name).stem + '.x86.o')
        run([zig, 'c++', '-target', 'x86-windows-gnu', *COMMON,
             '-I', ROOT / 'src/third_party/vulkan', '-c', ROOT / 'src/client' / name, '-o', obj])
        objects.append(obj)
    # GTAIV.exe at any load address (Windows relocates it); shared with VCCore and VCBudget (2026-12-06)
    image = output / 'vc_image.x86.o'
    run([zig, 'cc', '-target', 'x86-windows-gnu', '-O2', '-Wall', '-c', ROOT.parent / 'vccore/vc_image.c', '-o', image])
    objects.append(image)
    client = output / 'VCRender.asi'
    run([zig, 'c++', '-target', 'x86-windows-gnu', '-shared', '-s', '-o', client,
         *objects, '-luser32', '-lgdi32', '-luuid'])
    host = output / 'VCRenderHost.exe'
    run([zig, 'c++', '-target', 'x86_64-windows-gnu', *COMMON, '-municode',
         '-Wl,--subsystem,windows', '-s', '-I', ROOT / 'src/third_party/vulkan',
         ROOT / 'src/server/vcr_host.cpp', ROOT / 'src/server/vcr_host_vk.cpp',
         ROOT / 'src/upscale/vc_upscale_server.cpp', '-o', host,
         '-luser32', '-lshell32', '-luuid', '-lpsapi'])
    for path in (client, host):
        data = bytearray(path.read_bytes()); pe = struct.unpack_from('<I', data, 60)[0]
        assert data[pe:pe + 4] == b'PE\0\0'
        struct.pack_into('<I', data, pe + 8, 0); path.write_bytes(data)
    records = {path.name: {'bytes': path.stat().st_size, 'sha256': sha(path),
                          'release_sha256': EXPECTED[path.name], 'matches_release': sha(path) == EXPECTED[path.name]}
               for path in (client, host)}
    if args.tests:
        for name in ('physpool_test', 'streamdiag_test'):
            run([zig, 'c++', '-target', 'x86-windows-gnu', '-std=c++17', '-O2',
                 '-fno-exceptions', '-fno-rtti', '-o', output / (name + '.exe'),
                 ROOT / 'tests' / (name + '.cpp')])
    (output / 'build.json').write_text(json.dumps({'compiler': 'Zig ' + version,
        'artifacts': records, 'commands': commands,
        'sources': {str(p.relative_to(ROOT)): sha(p) for p in sorted((ROOT / 'src').rglob('*')) if p.is_file()}}, indent=2) + '\n')
    print(json.dumps(records, indent=2))
    if args.check_release and not all(row['matches_release'] for row in records.values()):
        raise SystemExit('Build does not reproduce the release; inspect build.json.')

if __name__ == '__main__':
    main()
