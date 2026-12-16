#!/usr/bin/env python3
"""Report Mozilla-derived CA changes; never replace the bundled trust store automatically."""
import argparse, hashlib, json, re, ssl, subprocess, urllib.request
from datetime import datetime, timezone, timedelta
from pathlib import Path

def inventory(data):
    blocks = re.findall(rb'-----BEGIN CERTIFICATE-----\s*.*?-----END CERTIFICATE-----', data, re.S)
    if not 1 <= len(blocks) <= 512 or data.count(b'-----BEGIN CERTIFICATE-----') != len(blocks):
        raise ValueError('Invalid certificate bundle')
    result = {}
    for pem in blocks:
        der = ssl.PEM_cert_to_DER_cert(pem.decode('ascii'))
        fp = hashlib.sha256(der).hexdigest()
        out = subprocess.check_output(['openssl','x509','-noout','-enddate','-subject'],input=pem,timeout=10).decode()
        expiry = datetime.strptime(out.splitlines()[0].split('=',1)[1],'%b %d %H:%M:%S %Y GMT').replace(tzinfo=timezone.utc)
        result[fp] = {'expires':expiry.isoformat(), 'subject':out.splitlines()[1]}
    return result

def main():
    p=argparse.ArgumentParser();p.add_argument('root',type=Path);p.add_argument('--local-only',action='store_true');p.add_argument('--report',type=Path,default=Path('ca-report.json'));a=p.parse_args()
    report={'status':'incomplete','checked_at':datetime.now(timezone.utc).isoformat()}
    try:
        data=(a.root/'data/cacert.pem').read_bytes();header=(a.root/'src/ca_bundle_hash.h').read_text()
        digest=hashlib.sha256(data).hexdigest();expected=''.join(re.findall(r'0x([a-fA-F0-9]{2})',header)).lower()
        if digest!=expected or int(re.search(r'kCaBundleSize = (\d+)',header)[1])!=len(data):raise ValueError('Bundled CA hash or length mismatch')
        local=inventory(data);now=datetime.now(timezone.utc)
        report.update(bundle_sha256=digest,certificate_count=len(local),expires_within_90_days=[v for v in local.values() if datetime.fromisoformat(v['expires'])<=now+timedelta(days=90)])
        if not a.local_only:
            with urllib.request.urlopen('https://curl.se/ca/cacert.pem',timeout=45) as r:
                if r.geturl()!='https://curl.se/ca/cacert.pem':raise ValueError('Unexpected upstream URL')
                upstream=r.read(1024*1024+1)
            if len(upstream)>1024*1024:raise ValueError('Oversized upstream bundle')
            remote=inventory(upstream)
            report.update(upstream_sha256=hashlib.sha256(upstream).hexdigest(),upstream_count=len(remote),not_in_upstream=[{'sha256':k,**local[k]} for k in sorted(local.keys()-remote.keys())],new_upstream_roots=[{'sha256':k,**remote[k]} for k in sorted(remote.keys()-local.keys())])
        report['status']='review-required' if report['expires_within_90_days'] or report.get('not_in_upstream') or report.get('new_upstream_roots') else 'checked'
    except Exception as e:report['error']=str(e)
    a.report.write_text(json.dumps(report,indent=2)+'\n');print('CA maintenance:',report['status'],report.get('certificate_count'),report.get('error',''))
    return int(report['status']=='incomplete')
if __name__=='__main__':raise SystemExit(main())
