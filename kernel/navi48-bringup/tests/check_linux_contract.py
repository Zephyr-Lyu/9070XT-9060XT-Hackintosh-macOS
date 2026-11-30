from pathlib import Path
import re
root=Path(__file__).resolve().parents[2]
linux=root/'ref/fetch/linux-v6.19/drivers/gpu/drm/amd'
vcn=(linux/'amdgpu/amdgpu_vcn.h').read_text()
def structure(name):
 start=vcn.index('struct '+name+' {')
 begin=vcn.index('{',start);depth=1;end=begin+1
 while depth:
  depth+=(vcn[end]=='{')-(vcn[end]=='}');end+=1
 assert vcn[end]==';'
 return vcn[start:end+1]
names=['amdgpu_fw_shared_unified_queue_struct','amdgpu_fw_shared_fw_logging',
 'amdgpu_vcn_rb_setup_info','amdgpu_fw_shared_rb_setup','amdgpu_fw_shared_smu_interface_info',
 'amdgpu_fw_shared_drm_key_wa','amdgpu_vcn5_fw_shared']
macro=re.search(r'^#define MAX_NUM_VCN_RB_SETUP .+$',vcn,re.M)[0]
text='#include <stdint.h>\n#include <stddef.h>\n'+macro+'\n'+'\n'.join(map(structure,names))
text+='''
static_assert(sizeof(amdgpu_vcn5_fw_shared)==532,"Linux VCN5 shared size");
static_assert(offsetof(amdgpu_vcn5_fw_shared,sq)==16,"sq offset");
static_assert(offsetof(amdgpu_fw_shared_unified_queue_struct,queue_mode)==1,"mode offset");
static_assert(offsetof(amdgpu_vcn5_fw_shared,fw_log)==32,"logging offset");
int main(){return 0;}
'''
(root/'kext/tests/build/linux_layout.cpp').write_text(text)
psp=(linux/'amdgpu/psp_gfx_if.h').read_text()
for name,value in [('VCN',13),('VCN1',58),('VCN0_RAM',49)]:
 assert int(re.search(r'GFX_FW_TYPE_'+name+r'\s*=\s*(\d+)',psp)[1])==value
irq=(linux/'include/ivsrcid/vcn/irqsrcs_vcn_5_0.h').read_text()
for name,value in [('VCN_5_0__SRCID__UVD_ENC_GENERAL_PURPOSE',119),('VCN_5_0__SRCID_UVD_POISON',160)]:
 assert int(re.search(r'#define\s+'+name+r'\s+(\d+)',irq)[1])==value
for name,value in [('VCN_ENC_CMD_END',1),('VCN_ENC_CMD_NO_OP',0)]:
 assert int(re.search(r'#define\s+'+name+r'\s+(0x\w+)',vcn)[1],16)==value
print('Pinned Linux PSP types, interrupt sources, packet opcodes and shared layout checked')
