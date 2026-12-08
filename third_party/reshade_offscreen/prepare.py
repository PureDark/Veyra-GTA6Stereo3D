"""Prepare clean pinned source without altering the upstream checkout."""
from pathlib import Path
import argparse, io, json, shutil, subprocess, zipfile
p=argparse.ArgumentParser()
p.add_argument('--upstream',required=True,type=Path)
p.add_argument('--output',required=True,type=Path)
a=p.parse_args();here=Path(__file__).resolve().parent
manifest=json.loads((here/'UPSTREAM.json').read_text(encoding='utf-8'))
if a.output.exists() and any(a.output.iterdir()):raise SystemExit('output must be empty')
a.output.mkdir(parents=True,exist_ok=True)
def git(*args):return subprocess.check_output(['git','-C',str(a.upstream),*args])
for entry in manifest['submodules']:
 expected,path,*_=entry.strip().split()
 actual=subprocess.check_output(['git','-C',str(a.upstream/path),'rev-parse','HEAD'],text=True).strip()
 if actual!=expected:raise SystemExit('dependency mismatch: '+path)
archive=zipfile.ZipFile(io.BytesIO(git('archive','--format=zip',manifest['commit'])))
for entry in archive.infolist():
 path=a.output/entry.filename
 if not path.resolve().is_relative_to(a.output.resolve()):raise SystemExit('invalid archive path')
archive.extractall(a.output)
subprocess.run(['git','apply','--no-index',str(here/'offscreen.patch')],cwd=a.output,check=True)
shutil.copy2(here/'version.h',a.output/'res/version.h')
(a.output/'UPSTREAM_COMMIT').write_text(manifest['commit']+'\n')
print(a.output.resolve())
