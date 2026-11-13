#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check the actual Git index before committing or exporting the public tree."""
import hashlib
import json
import posixpath
import re
import subprocess
from pathlib import Path, PurePosixPath


PATTERNS = (
    rb"-----BEGIN [A-Z ]*PRIVATE KEY-----",
    rb"\bAKIA[A-Z0-9]{16}\b",
    rb"\bgh[pousr]_[A-Za-z0-9]{30,}\b",
    rb"(?im)^\s*(?:password|psk|api_key|access_token)\s*=\s*\S+",
    rb"/" + rb"Users/[^/\s]+/",
    rb"/" + rb"home/[^/\s]+/",
    rb"\b192\.168\.\d{1,3}\.\d{1,3}\b",
    rb"\b10\.136\.177\.\d{1,3}\b",
)


def read_index(root):
    records = subprocess.check_output(
        ['git', '-C', str(root), 'ls-files', '--stage', '-z']).split(b'\0')
    files = {}
    for record in filter(None, records):
        meta, path = record.split(b'\t', 1)
        mode, oid, stage = meta.decode().split()
        if stage != '0':
            raise ValueError('Unmerged index entry: ' + path.decode())
        data = b'' if mode == '160000' else subprocess.check_output(
            ['git', '-C', str(root), 'cat-file', 'blob', oid])
        files[path.decode()] = (mode, data)
    return files


def audit(files):
    errors = []
    if 'PUBLIC_FILES.txt' not in files:
        return ['PUBLIC_FILES.txt is not staged']
    inventory = files['PUBLIC_FILES.txt'][1].decode('utf-8').splitlines()
    expected = set(inventory)
    if len(expected) != len(inventory):
        errors.append('Duplicate entries in PUBLIC_FILES.txt')
    for path in expected:
        parts = PurePosixPath(path).parts
        if not parts or path.startswith('/') or '..' in parts or str(PurePosixPath(path)) != path:
            errors.append('Invalid inventory path: ' + path)
    for path in sorted(set(files) - expected):
        errors.append('Not in public inventory: ' + path)
    for path in sorted(expected - set(files)):
        errors.append('Not staged: ' + path)
    for path, (mode, data) in files.items():
        if mode not in ('100644', '100755'):
            errors.append('Symlink, gitlink or unsupported mode: ' + path)
        if len(data) > 2 * 1024 * 1024 or b'\0' in data:
            errors.append('Binary or oversized payload: ' + path)
            continue
        try:
            text = data.decode('utf-8')
        except UnicodeDecodeError:
            errors.append('Non-UTF-8 payload: ' + path)
            continue
        if any(re.search(pattern, data) for pattern in PATTERNS):
            errors.append('Potential secret or machine-specific identifier: ' + path)
        if path.endswith('.md'):
            for link in re.findall(r'\[[^\]]*\]\(([^)]+)\)', text):
                if re.match(r'[a-zA-Z][a-zA-Z0-9+.-]*:', link) or link.startswith('#'):
                    continue
                target = posixpath.normpath(posixpath.join(posixpath.dirname(path), link.split('#')[0]))
                if target not in expected:
                    errors.append(f'Unpublished link target in {path}: {target}')
    if 'kernel/manifest.json' in files:
        try:
            manifest = json.loads(files['kernel/manifest.json'][1])
            assets = {p for p in expected if p.startswith('kernel/') and p != 'kernel/manifest.json'}
            if set(manifest['sha256']) != assets:
                errors.append('Kernel manifest does not cover the kernel inventory exactly')
            for path, expected_hash in manifest['sha256'].items():
                if path not in files or hashlib.sha256(files[path][1]).hexdigest() != expected_hash:
                    errors.append('Kernel asset hash mismatch: ' + path)
        except (ValueError, KeyError, TypeError):
            errors.append('Invalid kernel manifest')
    return errors


def main():
    root = Path(__file__).resolve().parents[1]
    try:
        files = read_index(root)
        errors = audit(files)
    except (ValueError, subprocess.CalledProcessError) as error:
        print('FAIL:', error)
        return 1
    for error in errors:
        print('FAIL:', error)
    if not errors:
        print(f'PASS: {len(files)} public files; inventory, text scan, links and kernel hashes checked')
    return bool(errors)


if __name__ == '__main__':
    raise SystemExit(main())
