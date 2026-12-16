#!/usr/bin/env python3
"""Validate the generated Vita package and metadata before publication."""
import argparse
import json
from pathlib import Path
import re
import struct
import zipfile
import hashlib

ASSETS = ('sce_sys/icon0.png', 'sce_sys/livearea/contents/bg.png',
          'sce_sys/livearea/contents/startup.png', 'sce_sys/livearea/contents/template.xml',
          'data/cacert.pem', 'data/splash.png', 'data/ui-atlas.bin', 'data/ui-atlas-provenance.txt',
          'data/licenses/adventor.txt', 'data/licenses/lppl.tex')
EXPECTED = set(ASSETS) | {'eboot.bin', 'sce_sys/param.sfo'}

def require(ok, message):
    if not ok:
        raise ValueError(message)

def metadata(data):
    magic, version, keyoff, dataoff, count = struct.unpack_from('<4sIIII', data)
    require(magic == b'\0PSF' and version == 0x101 and count <= 128 and
            20 + 16*count <= keyoff <= dataoff <= len(data), 'Invalid SFO header')
    result = {}
    seen = set()
    for i in range(count):
        ko, fmt, size, maximum, off = struct.unpack_from('<HHIII', data, 20+16*i)
        start = keyoff + ko
        require(start < dataoff and 0 < size <= maximum and dataoff + off + maximum <= len(data), 'Invalid SFO field bounds')
        end = data.index(b'\0', start, dataoff)
        key = data[start:end].decode('ascii')
        require(key not in seen, 'Duplicate SFO key')
        seen.add(key)
        raw = data[dataoff+off:dataoff+off+size]
        if fmt == 0x204:
            require(raw.endswith(b'\0'), 'Unterminated SFO string')
            result[key] = raw[:-1].decode('utf-8')
    return result

def verify(root, vpk, version):
    with zipfile.ZipFile(vpk) as z:
        names = z.namelist()
        require(len(names) == len(EXPECTED) and set(names) == EXPECTED, 'Missing, extra or duplicate VPK members')
        require(z.testzip() is None, 'VPK CRC mismatch')
        for name in ASSETS:
            require(z.read(name) == (root/name).read_bytes(), 'Packaged asset differs from source: '+name)
        sfo = metadata(z.read('sce_sys/param.sfo'))
        for key, value in {'TITLE_ID':'VLUN00001','APP_VER':version,'TITLE':'VitaLuna','CATEGORY':'gd'}.items():
            require(sfo.get(key) == value, 'Incorrect SFO '+key)
        eboot = z.read('eboot.bin')
        require(len(eboot) >= 4096 and eboot[:4] == b'SCE\0', 'Invalid SELF magic or length')
        linked = root/'build/app/eboot.bin'
        if linked.is_file():
            require(eboot == linked.read_bytes(), 'Packaged SELF differs from generated executable')
    return {'status':'verified','title_id':sfo['TITLE_ID'],'app_version':sfo['APP_VER'],
            'vpk_sha256':hashlib.sha256(vpk.read_bytes()).hexdigest(), 'files':sorted(EXPECTED)}

def main():
    p=argparse.ArgumentParser(); p.add_argument('root', type=Path); p.add_argument('--vpk', type=Path); p.add_argument('--version'); p.add_argument('--report',type=Path); a=p.parse_args()
    version=a.version or re.search(r'set\(VITA_VERSION\s+"([0-9.]+)"\)',(a.root/'CMakeLists.txt').read_text())[1]
    report=verify(a.root,a.vpk or a.root/'VitaLuna.vpk',version)
    if a.report:a.report.write_text(json.dumps(report,indent=2)+'\n')
    print('VPK verified:',report['title_id'],report['app_version'],report['vpk_sha256'])
if __name__=='__main__': main()
