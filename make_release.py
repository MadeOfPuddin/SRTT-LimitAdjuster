"""Builds the plugin and assembles the release:

    python make_release.py             # build + assemble
    python make_release.py --no-build  # reuse build\\LimitAdjuster.asi

Output: dist\\SRTT-LimitAdjuster_v<version>\\ and dist\\SRTT-LimitAdjuster_v<version>.zip
(version from ADJUSTER_VERSION in src\\srtt_limit_adjuster.cpp).
"""
import os
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.abspath(__file__))


def version():
    src = open(os.path.join(ROOT, 'src', 'srtt_limit_adjuster.cpp'), encoding='utf-8').read()
    return re.search(r'#define ADJUSTER_VERSION "([^"]+)"', src).group(1)


def main():
    ver = version()
    asi = os.path.join(ROOT, 'build', 'LimitAdjuster.asi')
    if '--no-build' not in sys.argv:
        subprocess.check_call(['cmd', '/c', os.path.join(ROOT, 'build.bat')], cwd=ROOT)
    if not os.path.exists(asi):
        raise SystemExit('build\\LimitAdjuster.asi missing -- run build.bat')

    name = f'SRTT-LimitAdjuster_v{ver}'
    out = os.path.join(ROOT, 'dist', name)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(os.path.join(out, 'game_folder'))

    def put(src, dst):
        shutil.copyfile(os.path.join(ROOT, src), os.path.join(out, dst))

    for f in ['README.md', 'CHANGELOG.md', 'THIRD_PARTY_LICENSES.md']:
        put(f, f)
    put('LICENSE', 'LICENSE.txt')
    put(asi, os.path.join('game_folder', 'LimitAdjuster.asi'))
    put('LimitAdjuster.ini', os.path.join('game_folder', 'LimitAdjuster.ini'))

    zpath = out + '.zip'
    with zipfile.ZipFile(zpath, 'w', zipfile.ZIP_DEFLATED) as z:
        for root, dirs, files in os.walk(out):
            dirs.sort()
            for f in sorted(files):
                full = os.path.join(root, f)
                z.write(full, os.path.join(name, os.path.relpath(full, out)))
    print(f'release: {out}\nzip:     {zpath} ({os.path.getsize(zpath) // 1024} KB)')


if __name__ == '__main__':
    main()
