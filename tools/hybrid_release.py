#!/usr/bin/env python3
"""Hybrid release signing: Ed25519 plus ML-DSA-65 (post-quantum) over one manifest.

Both signatures must verify, so a forgery needs both algorithms broken.
Needs OpenSSL 3.5 or newer (set OPENSSL=/path/to/openssl if it isn't first on PATH).
See docs/RELEASING.md for key generation, signing and verification.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

FILES = ('VitaLuna.vpk', 'sbom.cdx.json', 'ca-report.json', 'vpk-verification.json')
SCHEME = 'VitaLuna-release-v3/Ed25519+ML-DSA-65/SHA-512'
ALGS = ('ED25519', 'ML-DSA-65')
SIGS = ('release-ed25519.sig', 'release-mldsa65.sig')
PUBS = ('release-ed25519.pem', 'release-mldsa65.pem')
SIZES = (64, 3309)
MANIFEST = 'release-manifest.json'


def run(*args):
    return subprocess.check_output([os.environ.get('OPENSSL', 'openssl'), *map(str, args)],
                                   stderr=subprocess.PIPE, timeout=30)


def regular(path):
    if path.is_symlink() or not path.is_file():
        raise ValueError(f'Missing or non-regular file: {path}')
    return path


def public_fingerprint(path, algorithm):
    regular(path)
    desc = run('pkey', '-pubin', '-in', path, '-text_pub', '-noout').splitlines()[0]
    if desc != (algorithm + ' Public-Key:').encode():
        raise ValueError('Incorrect key algorithm: ' + algorithm)
    der = run('pkey', '-pubin', '-in', path, '-outform', 'DER')
    return hashlib.sha256(der).hexdigest()


def digest(path):
    with regular(path).open('rb') as f:
        return hashlib.file_digest(f, 'sha512').hexdigest()


def canonical(obj):
    return (json.dumps(obj, sort_keys=True, separators=(',', ':'), ensure_ascii=True) + '\n').encode()


def manifest(root, keys, version, repo, commit, run_id):
    if not re.fullmatch(r'v[0-9]+\.[0-9]+', version) or not re.fullmatch(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+', repo):
        raise ValueError('Invalid release identity')
    if not re.fullmatch(r'[0-9a-f]{40}', commit) or not re.fullmatch(r'[0-9]+', run_id):
        raise ValueError('Invalid build identity')
    return {'scheme': SCHEME, 'version': version, 'repository': repo, 'commit': commit,
            'run_id': run_id, 'files': {n: digest(root/n) for n in FILES},
            'keys': {a: public_fingerprint(k, a) for a, k in zip(ALGS, keys)}}


def verify(root, keys, version, repo):
    raw = regular(root/MANIFEST).read_bytes()
    if len(raw) > 16384:
        raise ValueError('Oversized manifest')
    obj = json.loads(raw)
    expected = manifest(root, keys, version, repo, obj['commit'], obj['run_id'])
    if raw != canonical(expected):
        raise ValueError('Manifest does not match trusted policy, identity, keys or file hashes')
    for key, name, size in zip(keys, SIGS, SIZES):
        sig = regular(root/name)
        if sig.stat().st_size != size:
            raise ValueError('Wrong signature size: ' + name)
        run('pkeyutl', '-verify', '-pubin', '-inkey', key, '-rawin', '-in', root/MANIFEST, '-sigfile', sig)
    return expected


def sign(root, private, version, repo, commit, run_id):
    pubs = [root/n for n in PUBS]
    for key, pub in zip(private, pubs):
        regular(key)
        pub.write_bytes(run('pkey', '-in', key, '-pubout'))
    obj = manifest(root, pubs, version, repo, commit, run_id)
    (root/MANIFEST).write_bytes(canonical(obj))
    for key, sig in zip(private, SIGS):
        run('pkeyutl', '-sign', '-inkey', key, '-rawin', '-in', root/MANIFEST, '-out', root/sig)
    verify(root, pubs, version, repo)


def selftest():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)/'release'; root.mkdir()
        keys = [Path(tmp)/f'key{i}.pem' for i in range(2)]
        for alg, key in zip(ALGS, keys):
            run('genpkey', '-algorithm', alg, '-out', key)
        for n in FILES:
            (root/n).write_bytes(('test fixture '+n).encode())
        args = ('v0.43', 'Arterious/VitaLuna')
        sign(root, keys, *args, 'a'*40, '123')
        pubs = [root/n for n in PUBS]
        verify(root, pubs, *args)
        def reject(label, fn):
            try: fn()
            except (ValueError, KeyError, TypeError, subprocess.CalledProcessError, OSError):
                print('PASS rejection:', label); return
            raise AssertionError('Accepted invalid release: '+label)
        for name in (*FILES, *SIGS, MANIFEST):
            p = root/name; old = p.read_bytes()
            p.write_bytes(old[:-1]+bytes([old[-1]^1]))
            reject('tampered '+name, lambda: verify(root, pubs, *args))
            p.write_bytes(old)
            p.unlink()
            reject('missing '+name, lambda: verify(root, pubs, *args))
            p.write_bytes(old)
        reject('wrong version', lambda: verify(root, pubs, 'v0.44', args[1]))
        reject('wrong repository', lambda: verify(root, pubs, args[0], 'other/repo'))
        reject('swapped keys', lambda: verify(root, pubs[::-1], *args))
        for i, alg in enumerate(ALGS):
            other = Path(tmp)/'other.pem'; otherpub = Path(tmp)/'other.pub'
            run('genpkey', '-algorithm', alg, '-out', other)
            otherpub.write_bytes(run('pkey', '-in', other, '-pubout'))
            alt = pubs.copy(); alt[i] = otherpub
            reject('substituted '+alg, lambda: verify(root, alt, *args))
        old = (root/MANIFEST).read_bytes(); obj = json.loads(old); obj['scheme']='Ed25519-only'
        (root/MANIFEST).write_bytes(canonical(obj))
        reject('classical-only downgrade', lambda: verify(root, pubs, *args))
        (root/MANIFEST).write_bytes(old)
        verify(root, pubs, *args)
        print('PASS hybrid signing and negative tests')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='cmd', required=True)
    sub.add_parser('self-test')
    for name in ('sign', 'verify'):
        p = sub.add_parser(name); p.add_argument('directory', type=Path)
        p.add_argument('--ed25519', required=True, type=Path); p.add_argument('--mldsa65', required=True, type=Path)
        p.add_argument('--version', required=True); p.add_argument('--repo', required=True)
        if name == 'sign':
            p.add_argument('--commit', required=True); p.add_argument('--run-id', required=True)
    a = parser.parse_args()
    if a.cmd == 'self-test': selftest(); return
    keys = [a.ed25519, a.mldsa65]
    if a.cmd == 'sign': sign(a.directory, keys, a.version, a.repo, a.commit, a.run_id)
    else: verify(a.directory, keys, a.version, a.repo)
    print('Both signatures and all release hashes verified.')

if __name__ == '__main__':
    main()
