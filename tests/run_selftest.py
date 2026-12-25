"""Offline checks of LimitAdjuster. Run `build.bat selftest` first.

    python tests/run_selftest.py <game dir> <scratch dir> <PackfileLoader.asi>

Loads the built ASI (and the SRTT Packfile Loader, which reports to it) into suspended copies of the real game exe; the game itself never starts.
selftest_inject.dll then runs the game's own functions on the raised structures. Runs, side by side:
  test  low starting values, so that [Auto] can grow them
  default  empty ini: [Effects] ExplosionTargets stays vanilla
  off   [Auto] Enabled=0: nothing grows; UI pools and items_inventory set to vanilla
  ext   the experimental extended animation file ids ([Anim] AnimFiles)
  dump  the shipped ini: every group must install (checks the log)
"""
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, 'build')
TEST_INI = ('[Homies]\nMainHomies=48\n[Stores]\nCameraViews=100\n[Vehicles]\nSlots=200\n[Items]\nItemsInventory=150\n'
            '[Audio]\nRadioCues=1000\nMixtapeTracks=200\nSoundBanks=600\n[Anim]\nAnimations=6800\n'
            '[Effects]\nExplosionTargets=1024\n[Diag]\nCrashLog=1\nSimLookups=1\nContainerFails=1\nGameMessages=1\n'
            # switches up to 2026-12-22: must be ignored now
            '[Content]\nAddedVehicles=0\nAddedWeapons=0\nAddedEffects=0\nDualAnimGroups=0\nDualBrass=0\nModGroupReload=0\nModGroupChecks=0\n'
            'ChassisCrush=0\nModSims=0\nModAnims=0\n')
EXT_INI = '[Effects]\nExplosionTargets=9000\nDecals=9000\n[Anim]\nAnimFiles=9000\n[Coop]\nItemIndexBits=16\n[Diag]\nCrashLog=1\n'
DEFAULT_INI = ''
OFF_INI = '[Auto]\nEnabled=0\n[Effects]\nDecals=256\n[Interface]\nUiElements=0\n[Items]\nItemsInventory=110\n'
# a file an earlier build wrote: must be neither read nor touched
OLD_PEAKS = '[ExplosionTargets]\nPeak=2000\nLimit=2000\n[VintPeaks]\nVintTweens=9000\n[InterfacePool]\nMinFree=0\nExtra=9000000\n'


def run(game, scratch, loader, name, mode, ini):
    d = os.path.join(scratch, 'run_' + name)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    shutil.copyfile(os.path.join(BUILD, 'LimitAdjuster.asi'), os.path.join(d, 'LimitAdjuster.asi'))
    shutil.copyfile(loader, os.path.join(d, 'PackfileLoader.asi'))
    for f, text in (('LimitAdjuster.ini', ini), ('mode.txt', mode),
                    ('modules.txt', 'LimitAdjuster.asi\nPackfileLoader.asi\n')):
        with open(os.path.join(d, f), 'w') as h:
            h.write(text)
    with open(os.path.join(d, 'srtt_limit_adjuster_peaks.ini'), 'w') as h:
        h.write(OLD_PEAKS)
    inis = [os.path.join(d, f) for f in ('LimitAdjuster.ini', 'srtt_limit_adjuster_peaks.ini')]
    before = [open(f, 'rb').read() for f in inis]
    r = subprocess.run([os.path.join(BUILD, 'selftest_run.exe'), game, d], capture_output=True, text=True)
    log = open(os.path.join(d, 'LimitAdjuster.log'), errors='replace').read()
    bad = [l for l in log.splitlines()
           if any(w in l for w in ('NOT ', 'EXCEPTION', 'UNSUPPORTED', 'unexpected'))] if name == 'dump' else []
    if 'install done' not in log:
        bad.append('install did not finish')
    # the plugin only reads its settings: comments, values and line endings stay as the user left them
    bad += [f + ' was changed' for f, old in zip(inis, before) if open(f, 'rb').read() != old]
    return name, r.returncode, r.stdout.strip(), bad


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    game, scratch, loader = sys.argv[1:4]
    shipped = open(os.path.join(ROOT, 'LimitAdjuster.ini')).read()
    jobs = [('test', 'test', TEST_INI), ('ext', 'ext', EXT_INI), ('dump', 'dump', shipped),
            ('default', 'default', DEFAULT_INI), ('off', 'off', OFF_INI)]
    with ThreadPoolExecutor(len(jobs)) as ex:
        results = list(ex.map(lambda j: run(game, scratch, loader, *j), jobs))
    failed = False
    for name, rc, out, bad in results:
        print(f'=== {name}: exit {rc}\n{out}')
        for l in bad:
            print('  BAD LOG LINE:', l)
        failed |= rc != 0 or bool(bad)
    print('FAILED' if failed else 'ALL RUNS OK')
    return int(failed)


if __name__ == '__main__':
    sys.exit(main())
