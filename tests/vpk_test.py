#!/usr/bin/env python3
import importlib.util
from pathlib import Path
import struct
import tempfile
import zipfile

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('verify_vpk',root/'tools/verify_vpk.py')
m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
fields={'TITLE_ID':'VLUN00001','APP_VER':'00.52','TITLE':'VitaLuna','CATEGORY':'gd'}
def sfo(fields):
    keys=b''; data=b''; entries=b''
    for k,v in fields.items():
        raw=v.encode()+b'\0'; entries+=struct.pack('<HHIII',len(keys),0x204,len(raw),len(raw),len(data));keys+=k.encode()+b'\0';data+=raw
    return struct.pack('<4sIIII',b'\0PSF',0x101,20+len(entries),20+len(entries)+len(keys),len(fields))+entries+keys+data
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)/'test.vpk'; originals={n:(root/n).read_bytes() for n in m.ASSETS}; originals.update({'eboot.bin':b'SCE\0'+bytes(4096),'sce_sys/param.sfo':sfo(fields)})
    def write(items):
        with zipfile.ZipFile(p,'w') as z:
            for k,v in items.items():z.writestr(k,v)
    write(originals); assert m.verify(root,p,'00.52')['status']=='verified'
    for label,change in [('wrong version',{'sce_sys/param.sfo':sfo(dict(fields,APP_VER='00.45'))}),('wrong title',{'sce_sys/param.sfo':sfo(dict(fields,TITLE_ID='BAD000001'))}),('altered CA',{'data/cacert.pem':b'bad'}),('altered UI atlas',{'data/ui-atlas.bin':b'bad'}),('invalid SELF',{'eboot.bin':b'ELF\0'+bytes(4096)}),('unexpected file',{'extra.txt':b'bad'}),('malformed SFO',{'sce_sys/param.sfo':b'bad'})]:
        write(dict(originals,**change))
        try:m.verify(root,p,'00.52')
        except (ValueError,struct.error):pass
        else:raise AssertionError(label)
    missing=dict(originals);del missing['eboot.bin'];write(missing)
    try:m.verify(root,p,'00.52')
    except ValueError:pass
    else:raise AssertionError('missing eboot')
print('PASS: VPK structure, title/version, SELF magic, assets and eight malformed-package cases')
