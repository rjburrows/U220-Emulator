#!/usr/bin/env python3
"""Read-only owned-ROM regression; writes no Roland data."""
import argparse,json,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('probe');p.add_argument('rom_folder');a=p.parse_args()
expected=json.loads((Path(__file__).resolve().parents[1]/'references/reset-checkpoints.json').read_text())
for rev,entry in enumerate(expected):
    run=subprocess.run([a.probe,a.rom_folder,str(rev)],capture_output=True,text=True,check=True)
    if run.stdout!=entry['output']:raise SystemExit('Reset checkpoint changed for revision '+str(rev))
    print('PASS firmware 1.0'+str(rev)+': seven validated ROMs and exact reset checkpoint')
