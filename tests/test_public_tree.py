# SPDX-License-Identifier: MIT
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

SPEC = importlib.util.spec_from_file_location(
    'public_tree', Path(__file__).resolve().parents[1] / 'scripts/check-public-tree.py')
CHECK = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CHECK)


def fixture(extra=None):
    files = {'README.md': ('100644', b'# Example\n')}
    files.update(extra or {})
    files['PUBLIC_FILES.txt'] = ('100644', ('\n'.join(sorted([*files, 'PUBLIC_FILES.txt'])) + '\n').encode())
    return files


class PublicTree(unittest.TestCase):
    def test_clean_inventory(self):
        self.assertEqual(CHECK.audit(fixture()), [])

    def test_forced_private_addition(self):
        files = fixture()
        files['hw-dumps/private.txt'] = ('100644', b'not public')
        self.assertTrue(any('Not in public inventory' in e for e in CHECK.audit(files)))

    def test_secrets_and_binary(self):
        for data in [b'pass' + b'word=secret', '.'.join(map(str, [192, 168, 1, 2])).encode(), b'abc\0def']:
            with self.subTest(data_type='binary' if b'\0' in data else 'sensitive'):
                self.assertTrue(CHECK.audit(fixture({'sample.txt': ('100644', data)})))

    def test_gitlink_and_symlink(self):
        for mode in ['160000', '120000']:
            self.assertTrue(CHECK.audit(fixture({'dependency': (mode, b'')})))

    def test_missing_file_and_private_link(self):
        files = fixture({'docs/a.md': ('100644', b'[data](../hw-dumps/private.txt)')})
        self.assertTrue(any('Unpublished link' in e for e in CHECK.audit(files)))
        del files['docs/a.md']
        self.assertTrue(any('Not staged:' in e for e in CHECK.audit(files)))

    def test_kernel_integrity(self):
        manifest = {'sha256': {'kernel/config': hashlib.sha256(b'config').hexdigest()}}
        files = fixture({'kernel/config': ('100644', b'config'),
                         'kernel/manifest.json': ('100644', json.dumps(manifest).encode())})
        self.assertEqual(CHECK.audit(files), [])
        files['kernel/config'] = ('100644', b'changed')
        self.assertTrue(any('hash mismatch' in e for e in CHECK.audit(files)))

    def test_reads_staged_content_not_working_copy(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            subprocess.run(['git', 'init', '-q', directory], check=True)
            files = fixture()
            for path, (_, data) in files.items():
                (root / path).write_bytes(data)
            subprocess.run(['git', '-C', directory, 'add', '.'], check=True)
            (root / 'README.md').write_bytes(b'pass' + b'word=unstaged')
            self.assertEqual(CHECK.audit(CHECK.read_index(root)), [])
            subprocess.run(['git', '-C', directory, 'add', 'README.md'], check=True)
            self.assertTrue(CHECK.audit(CHECK.read_index(root)))


if __name__ == '__main__':
    unittest.main()
