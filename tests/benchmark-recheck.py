"""Compare a verified portable release with the current portable build."""
import argparse
import io
import runpy
import sys
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('release', type=Path)
parser.add_argument('extra', nargs='*', metavar='[sample-dir] [navigation=N[,N...]]')
mode = parser.add_mutually_exclusive_group()
mode.add_argument('--cold', action='store_const', const='all', help='compare fresh unbuffered archive copies with pre-read copies')
mode.add_argument('--cold-browse', dest='cold', action='store_const', const='browse',
                  help='run just the cold and warm browsing pairs, including time to visible thumbnails')
mode.add_argument('--switch-cpus', metavar='N,N,...', help='compare switching on selected logical CPUs (UI thread only)')
mode.add_argument('--soak', action='store_true', help='5000 switches and two memory recovery checks per version')
mode.add_argument('--exit-stress', action='store_true', help='32 fresh processes per version with varied close timing')
mode.add_argument('--close-during-read', action='store_true', help='close during a solid End seek (odd counts only)')
options = parser.parse_intermixed_args()
cases = []
if options.extra and options.extra[-1].startswith('navigation='):
    if options.soak or options.exit_stress or options.cold or options.switch_cpus is not None:
        parser.error('Use a preset or explicit navigation counts separately')
    try:
        counts = [int(n) for n in options.extra.pop().split('=', 1)[1].split(',')]
    except ValueError:
        parser.error('Expected comma-separated switch counts')
    if min(counts) < 1 or (options.close_during_read and any(n % 2 == 0 for n in counts)):
        parser.error('Use positive counts, odd only with --close-during-read')
    cases = [dict(count=n, close_during_read=options.close_during_read) for n in counts]
elif options.close_during_read:
    parser.error('--close-during-read requires navigation= with odd switch counts')
elif options.switch_cpus is not None:
    try:
        cpus = [int(n) for n in options.switch_cpus.split(',')]
    except ValueError:
        parser.error('Expected comma-separated logical CPU numbers')
    if len(cpus) < 2 or len(set(cpus)) != len(cpus) or not set(cpus).issubset(range(64)):
        parser.error('Select at least two distinct logical CPUs from 0 to 63')
    # Counterbalance both the executable order and the CPU order independently.
    cases = [dict(cpus=order) for order in (cpus, cpus[::-1]) for _ in range(2)]
elif options.soak:
    cases = [dict(count=5000, soak=True)]
elif options.exit_stress:
    # Close on either archive around the 40 ms thumbnail timer, then
    # cover the original details-view exit and an active solid decode.
    cases = [dict(count=n, icon_delay_ms=delay) for _ in range(3)
             for delay in (0, 40, 60, 120) for n in (1, 2)]
    cases += [dict(count=n) for n in (1, 2, 1, 2)]
    cases += [dict(count=1, close_during_read=True) for _ in range(4)]
if len(options.extra) > 1:
    parser.error('Expected at most one sample directory')
samples = Path(options.extra[0]) if options.extra else None
baseline = options.release
sys.argv.append('--portable-only')
globals().update({n:v for n,v in runpy.run_path(str(Path(__file__).with_name('benchmark-desktop.py'))).items()
                  if not n.startswith('__')})

data=baseline.read_bytes()
versions={'b43ca174ad5c0ebc7b6ad0097db38f6356bd9ec4c014638c1f969ae7772f40d2':'1.2.0',
          '0421195f5a832cd63471b49cf2379484bc9340d52f9825e318060117aa4ceabe':'1.3.0'}
version=versions.get(hashlib.sha256(data).hexdigest())
isolation.require(version,'Unexpected baseline ZIP')
if cases or options.cold:
    isolation.require(version=='1.3.0','Navigation and cold tests require the 1.3.0 release')
old=isolation.local(work/'baseline')
old.mkdir()
(old/'Config').mkdir()
with zipfile.ZipFile(io.BytesIO(data)) as z:
    for name in ('NSFW-Zip.exe','NSFW-ZipG.exe','7z.dll','Lang/zh-cn.txt','Lang/en.ttt'):
        path=old/name
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(z.read(name))
        if name.endswith('.exe'):isolation.check_portable(path)
        report['binaries'][path.name+':0']=sha(path)
managers[0]=old/'NSFW-Zip.exe'
extractors[0]=old/'NSFW-ZipG.exe'
report['programs'][0]=f'NSFW-Zip {version} Portable'
if samples:
    samples=isolation.local(samples)
    isolation.require(samples.parent==isolation.BUILD and samples.name.startswith('desktop-perf-'),
                      'Not a benchmark directory')
    prior=json.loads(isolation.local(samples/'report.json').read_text())['samples']
    def reuse(path):
        src=isolation.local(samples/path.parent.name/path.name)
        isolation.require(src.is_file() and not path.is_symlink(),'Invalid sample')
        shutil.copyfile(src,path)

if not cases and not options.cold:
    folder,expected,_,size=make_zip('batch')
    if samples:
        for path in folder.iterdir():reuse(path)
        isolation.require(fingerprint(manifest(folder))==prior['batch']['input'] and
                          fingerprint(expected)==prior['batch']['output'],'Batch samples changed')
    original=manifest(folder)
    report['samples']['batch']=dict(input=fingerprint(original),output=fingerprint(expected),bytes=size)
    for rep in range(6):
        for index in (rep%2,1-rep%2):
            extract('batch',folder,expected,index,rep)
            isolation.verify()
    if manifest(folder)!=original:raise AssertionError('Batch input changed')
if samples:
    pictures=work/'pictures'
    pictures.mkdir()
    for name in ('a.zip','b.7z'):reuse(pictures/name)
    report['samples']['pictures']=prior['pictures']
    isolation.require(manifest(pictures)==prior['pictures']['input'],'Image input changed')
    verify_images(pictures,prior['pictures']['output'])
else:
    pictures=create_images()
if options.cold:
    cache_comparison(pictures, browse_only=options.cold=='browse')
    isolation.verify()
    verify_images(pictures,report['samples']['pictures']['output'])
    isolation.require(manifest(pictures)==report['samples']['pictures']['input'],'Image input changed')
    print('PASS cold and warm inputs, output hashes, source handles and isolation',flush=True)
    raise SystemExit(0)
# Alternate the first program in each pair, using a fresh process each time.
for rep in range(len(cases) if cases else 4):
    for index in ((1,0) if options.soak else (rep%2,1-rep%2)):
        if cases:
            navigation(pictures,rep,index=index,**cases[rep])
        else:
            browser(pictures/'b.7z',10000,index,rep,thumbnails=True)
        isolation.verify()
        if cases:
            if manifest(pictures)!=report['samples']['pictures']['input']:raise AssertionError('Image input changed')
        elif not exclusive(pictures/'b.7z'):raise AssertionError('Archive still open')
verify_images(pictures,report['samples']['pictures']['output'])
if manifest(pictures)!=report['samples']['pictures']['input']:raise AssertionError('Image input changed')
print('PASS navigation' if cases else 'PASS batch and browsing',
      'with verified samples, source handles and isolation',flush=True)
