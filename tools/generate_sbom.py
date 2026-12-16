#!/usr/bin/env python3
"""CycloneDX inventory of pinned sources and linked SDK libraries; no invented versions."""
import argparse,hashlib,json,re,uuid
from pathlib import Path
from datetime import datetime,timezone

def main():
 p=argparse.ArgumentParser();p.add_argument('root',type=Path);p.add_argument('--output',type=Path,default=Path('sbom.cdx.json'));a=p.parse_args();root=a.root
 components=[]
 def add(name,version=None,hashes=None,props=None):
  c={'type':'library','name':name,'bom-ref':name}
  if version:c['version']=version
  if hashes:c['hashes']=hashes
  if props:c['properties']=[{'name':k,'value':str(v)} for k,v in props.items()]
  components.append(c)
 def digest(f):return [{'alg':'SHA-256','content':hashlib.sha256(f.read_bytes()).hexdigest()}]
 provenance=(root/'dependency-provenance.txt').read_text();parent=None;count=0
 for line in provenance.splitlines():
  if line.startswith("arm-vita-eabi-gcc "):break
  if line.startswith('Linked '):continue  # build.sh's linker map check, not a checkout
  m=re.fullmatch(r'(https://github.com/[^ ]+) ([^ ]+) ([0-9a-f]{40})',line)
  if m:
   parent=m[1].split('github.com/')[1];add(parent,m[2],props={'vitaluna:git-commit':m[3]});count+=1;continue
  m=re.fullmatch(r' ([0-9a-f]{40}) ([^ ]+)(?: .*)?',line)
  if m and parent:add(parent+'/'+m[2],props={'vitaluna:git-commit':m[1]})
  elif line.strip():raise ValueError('Unrecognised provenance line')
 if count!=6:raise ValueError('Expected six upstream dependency checkouts')
 header=root/'third_party/nlohmann/json.hpp';version='.'.join(re.search(r'^#define NLOHMANN_JSON_VERSION_'+k+r'\s+(\d+)',header.read_text(),re.M)[1] for k in ('MAJOR','MINOR','PATCH'));add('nlohmann/json',version,digest(header))
 for name in ['qrcodegen.c','qrcodegen.h']:add('qrcodegen/'+name,hashes=digest(root/'third_party/qrcodegen'/name),props={'vitaluna:version-status':'unknown vendored revision'})
 add('CA trust bundle',hashes=digest(root/'data/cacert.pem'))
 add('TeX Gyre Adventor-derived UI raster atlas','2.501',digest(root/'data/ui-atlas.bin'),props={'vitaluna:license':'GUST Font License / LPPL 1.3c or later','vitaluna:provenance':'data/ui-atlas-provenance.txt'})
 # Report actual archive references from the linker map, not guessed SDK package versions.
 linkmap=(root/'build/app/VitaLuna.map').read_text(errors='replace')
 archives=sorted(set(re.findall(r'(?<![\w.-])(lib[\w.+-]+\.a)(?=\(|\s|$)',linkmap)))
 if not archives:raise ValueError('No static archives in linker map')
 for lib in archives:add('linked archive/'+lib,props={'vitaluna:version-status':'see pinned SDK image or dependency provenance; exact archive version not independently resolved'})
 sdk=(root/'SDK-image.txt').read_text().strip();vpk=root/'VitaLuna.vpk';version=re.search(r'set\(VITA_VERSION\s+"([0-9.]+)"\)',(root/'CMakeLists.txt').read_text())[1]
 bom={'bomFormat':'CycloneDX','specVersion':'1.6','serialNumber':'urn:uuid:'+str(uuid.uuid4()),'version':1,'metadata':{'timestamp':datetime.now(timezone.utc).isoformat(),'component':{'type':'application','name':'VitaLuna','version':version,'hashes':digest(vpk)},'properties':[{'name':'vitaluna:sdk-image','value':sdk},{'name':'vitaluna:coverage','value':'Pinned upstream source, vendored file hashes, trust bundle and linked archive names; SDK archive versions unresolved.'}]},'components':components}
 a.output.write_text(json.dumps(bom,indent=2)+'\n');print('SBOM components:',len(components))
if __name__=='__main__':main()
