"""Reuse the pinned Linux ABI probe, with Sample Morph identity and state checks."""
import os
from pathlib import Path
import resource
import shutil
import subprocess
import sys
import tempfile
from prepare import HERE, DUB, once

def verify(old, new):
    if old.samefile(new):
        raise ValueError('baseline and candidate must be distinct')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        source = (DUB / 'probe.cpp').read_text()
        prefix, _ = source.split('int main(int argc,char** argv)')
        # The 3/4-beat echo test applies only to Dub Relay.
        prefix = once(prefix, '    if(candidate)checkRelease(m);', '')
        (work / 'probe.cpp').write_text(prefix + (HERE / 'verify.cpp').read_text())
        shutil.copyfile(DUB / 'DubSteps.inc', work / 'DubSteps.inc')
        build = once((DUB / 'build-host.sh').read_text(), ' -o "$dest/host-probe"',
                     ' public.sdk/source/common/memorystream.cpp -o "$dest/host-probe"')
        (work / 'build-host.sh').write_text(build)
        subprocess.run(['bash', 'build-host.sh'], cwd=work, check=True)
        result = subprocess.run([work/'host-probe', old, new], cwd=work, timeout=60,
                                stdout=subprocess.PIPE, text=True)
        print(result.stdout, end='')
        result.check_returncode()
        rows = [s for s in result.stdout.splitlines() if s.startswith('param ')]
        if len(rows) != 34 or rows[:17] != rows[17:]:
            raise ValueError('parameter catalogue changed')

if __name__ == '__main__':
    if len(sys.argv) != 3 or not Path(os.environ['SDK']).is_absolute():
        sys.exit('Set SDK to an absolute path and run verify.py BASELINE_SO CANDIDATE_SO')
    verify(*(Path(v).resolve(strict=True) for v in sys.argv[1:]))
