"""Builds NetAssay-Setup-<version>.exe, which installs NetAssay on a PC without Qt.

    python packaging/package.py <output folder>

Needs the Qt kit of CMakePresets.json and the C# compiler that is part of Windows.
"""
import io
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HERE = ROOT / 'packaging'
QT = Path('C:/Qt/6.12.0/mingw_64')
TOOLS = [QT / 'bin', Path('C:/Qt/Tools/mingw1310_64/bin'), Path('C:/Qt/Tools/CMake_64/bin'), Path('C:/Qt/Tools/Ninja')]
CSC = Path(os.environ['WINDIR']) / 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
VERSION = re.search(r'VERSION (\d+\.\d+\.\d+)', (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8').split('project(', 1)[1]).group(1)
ENV = dict(os.environ, PATH=os.pathsep.join([str(t) for t in TOOLS] + [os.environ['PATH']]))


def run(*args):
    print('>', Path(str(args[0])).name, *[str(a) for a in args[1:]][:4], flush=True)
    subprocess.run([str(a) for a in args], check=True, env=ENV, cwd=ROOT)


def csharp(out, *extra):
    run(CSC, '/nologo', '/target:winexe', '/platform:anycpu', '/optimize+', '/warnaserror+', '/out:%s' % out,
        '/win32icon:%s' % (ROOT / 'resources/brand/netassay.ico'), '/win32manifest:%s' % (HERE / 'setup.manifest'),
        '/r:System.IO.Compression.dll', '/r:System.IO.Compression.FileSystem.dll', *extra, HERE / 'Setup.cs', work / 'Version.cs')


out_dir = Path(sys.argv[1]).resolve()
work = ROOT / 'build' / 'package'
app = work / 'app'
if app.exists():
    shutil.rmtree(app)
app.mkdir(parents=True)
out_dir.mkdir(parents=True, exist_ok=True)

# 1. The program, without any path of this PC in it.
build = ROOT / 'build' / 'package-release'
run('C:/Qt/Tools/CMake_64/bin/cmake.exe', '--preset', 'mingw-release', '-B', build, '-DNETASSAY_PACKAGE=ON')
run('C:/Qt/Tools/CMake_64/bin/cmake.exe', '--build', build, '--target', 'netman')
shutil.copy2(build / 'netman.exe', app / 'NetAssay.exe')
run('C:/Qt/Tools/mingw1310_64/bin/strip.exe', app / 'NetAssay.exe')

# 2. The parts of Qt that it uses.
run(QT / 'bin/windeployqt.exe', '--release', '--no-translations', '--no-opengl-sw', '--no-system-d3d-compiler', '--no-system-dxc-compiler', '--skip-plugin-types', 'generic,networkinformation,tls',
    '--compiler-runtime', app / 'NetAssay.exe')

# 3. The Bash scripts. Tests stay out; line ends must be LF.
for f in subprocess.run(['git', 'ls-files', 'backend'], cwd=ROOT, capture_output=True, text=True, check=True).stdout.split():
    if f.startswith('backend/tests/'):
        continue
    data = (ROOT / f).read_bytes().replace(b'\r\n', b'\n')
    (app / f).parent.mkdir(parents=True, exist_ok=True)
    (app / f).write_bytes(data)
(app / 'prepare-ubuntu.sh').write_bytes((HERE / 'prepare-ubuntu.sh').read_bytes().replace(b'\r\n', b'\n'))
(app / 'Prepare Ubuntu.cmd').write_bytes((HERE / 'Prepare Ubuntu.cmd').read_bytes().replace(b'\r\n', b'\n').replace(b'\n', b'\r\n'))
shutil.copytree(HERE / 'licenses', app / 'licenses')

# 4. No personal path may leave this PC.
for f in app.rglob('*'):
    if f.is_file() and (f.name == 'NetAssay.exe' or f.suffix in ('.sh', '.jq', '.cmd', '.txt')):
        data = f.read_bytes()
        for needle in (str(Path.home()), Path.home().as_posix()):
            if needle.encode() in data or needle.encode('utf-16-le') in data:
                sys.exit('%s contains the path %s' % (f, needle))

# 5. Uninstaller, payload, setup program.
(work / 'Version.cs').write_text('static partial class App { public const string Version = "%s"; }\n' % VERSION)
csharp(app / 'Uninstall.exe', '/define:UNINSTALLER')
with zipfile.ZipFile(work / 'payload.zip', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for f in sorted(app.rglob('*')):
        if f.is_file():
            z.write(f, f.relative_to(app).as_posix())
from PIL import Image
Image.open(ROOT / 'resources/brand/netassay.ico').save(work / 'logo.png')
setup = out_dir / ('NetAssay-Setup-%s.exe' % VERSION)
csharp(setup, '/resource:%s,payload.zip' % (work / 'payload.zip'), '/resource:%s,logo.png' % (work / 'logo.png'))
(out_dir / 'READ ME FIRST.txt').write_bytes((HERE / 'READ ME FIRST.txt').read_bytes().replace(b'\r\n', b'\n').replace(b'\n', b'\r\n'))
print('%s: %.1f MB' % (setup, setup.stat().st_size / 1e6))
