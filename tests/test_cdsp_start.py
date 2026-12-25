# SPDX-License-Identifier: MIT
from pathlib import Path
import subprocess
import tempfile
import unittest


HELPER = Path(__file__).resolve().parents[1] / 'userspace/pz13-cdsp-start.sh'


class CdspStart(unittest.TestCase):
    def test_startup(self):
        script = HELPER.read_text().replace('/sys/class/remoteproc/', './')
        self.assertNotIn('/sys/', script)
        # A regular file echoes writes. Model the kernel's state change on sleep.
        mock = """
seq() { echo 0 1 2 300; }
cat() {
    if [ "$1" = ./remoteproc1/state ] && [ -d "$1" ]; then
        echo offline
    else
        command cat "$@"
    fi
}
sleep() {
    if [ "$(cat ./remoteproc1/state)" = start ]; then
        echo "$1" >> starts
        echo "$result" >remoteproc1/state
    fi
}
"""
        for adsp, cdsp, result, ok, starts in [
            ('running', 'offline', 'running', True, 1),
            ('offline', 'offline', 'running', False, 0),
            ('running', 'running', 'running', True, 0),
            ('running', 'crashed', 'running', False, 0),
            ('running', 'offline', 'offline', False, 1),
            ('running', 'offline', 'crashed', False, 1),
            ('running', 'write-fails', 'running', False, 0),
            (None, 'offline', 'running', False, 0),
            ('running', None, 'running', False, 0),
        ]:
            with self.subTest(adsp=adsp, cdsp=cdsp, result=result), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                for i, (name, state) in enumerate([('adsp', adsp), ('cdsp', cdsp)]):
                    rp = root / f'remoteproc{i}'
                    rp.mkdir()
                    (rp / 'name').write_text(name)
                    if state == 'write-fails':
                        (rp / 'state').mkdir()
                    elif state is not None:
                        (rp / 'state').write_text(state)
                log = root / 'starts'
                log.touch()
                run = subprocess.run(['/bin/sh', '-c', mock + script], cwd=root,
                                     env={'result': result, 'PATH': '/usr/bin:/bin'},
                                     capture_output=True, timeout=3)
                self.assertEqual(run.returncode == 0, ok, run.stderr)
                self.assertEqual(len(log.read_text().splitlines()), starts)
