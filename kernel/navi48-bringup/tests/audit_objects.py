from pathlib import Path
import subprocess
root=Path(__file__).resolve().parents[2]
objects=list((root/'kext/build-vcn-present/src/amd').glob('vcn_*.o'))+[
 root/'kext/build-vcn-present/src/ipdiscovery.o',root/'kext/build-vcn-present/src/fw/fw_vcn_5_0_0.o']
assert len(objects)==6
undefined=set();defined=set()
for p in objects:
 for line in subprocess.check_output(['nm','-g',str(p)],text=True).splitlines():
  fields=line.split()
  if len(fields)>=2 and fields[-2]=='U':undefined.add(fields[-1])
  elif len(fields)>=3:defined.add(fields[-1])
internal={x for x in undefined if x.startswith('__ZN6amdgpu')}
external=undefined-defined-internal
baseline=set((root/'ref/nm-u-0.0.908.txt').read_text().splitlines())
added=external-baseline
text='PARTIAL OBJECT AUDIT ONLY; full kext undefined-symbol diff unavailable: full build stops on missing xlat12.h.\n'
text+='External references in VCN + existing discovery objects:\n'+'\n'.join(sorted(external))+'\n'
text+='New external references vs supplied 0.0.908 list: '+str(len(added))+'\n'+'\n'.join(sorted(added))+'\n'
text+='Existing internal driver references (not kernel imports):\n'+'\n'.join(sorted(internal))+'\n'
init=[]
for p in objects:
 if '__mod_init_func' in subprocess.check_output(['otool','-l',str(p)],text=True):init.append(str(p.relative_to(root)))
text+='Objects containing __mod_init_func: '+str(init)+'\n'
(root/'evidence/undefined-symbol-audit.txt').write_text(text)
print(text)
assert not added and not init
