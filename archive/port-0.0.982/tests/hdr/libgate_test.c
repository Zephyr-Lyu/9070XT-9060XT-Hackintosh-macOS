// The Vulkan library's own gate (acd_kext_call), run on the installed binary with a recording function in place of IOConnectCallMethod:
// which of the bundle's calls reach the kernel. Explains Metal 225's failure and proves Metal 226's channel.
#include <dlfcn.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
struct req { uint32_t version,size; uint64_t epoch,session,generation,request,ticket; uint32_t slot,reserved0; uint64_t reserved1; };
static int called; static uint32_t gsel, gnin; static uint64_t gin[8];
static int rec(uint32_t conn, uint32_t sel, const uint64_t *in, uint32_t nin, const void *si, size_t sis, uint64_t *o, uint32_t *no, void *so, size_t *sos) {
 (void)conn;(void)si;(void)sis;(void)so;(void)sos; called++; gsel=sel; gnin=nin; for(uint32_t i=0;i<nin&&i<8;i++)gin[i]=in[i];
 if(o&&no)for(uint32_t i=0;i<*no;i++)o[i]=0; return 0; }
typedef int (*call_t)(void *, uint32_t, const uint64_t *, uint32_t, const void *, size_t, uint64_t *, uint32_t *, void *, size_t *);
int main(int argc,char**argv){
 void *h=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL); if(!h){printf("dlopen: %s\n",dlerror());return 2;}
 void *pub=dlsym(h,"radv_darwin_n48n_call"); if(!pub){puts("no export");return 2;}
 call_t gate=(call_t)((char*)pub-0x1884f0+0x2f2920);   // nm: T _radv_darwin_n48n_call 1884f0, t _acd_kext_call 2f2920
 void *kext[8]={0}; kext[0]=(void*)rec; kext[5]=(void*)(uintptr_t)0x1234;
 int bad=0; uint64_t o[4]; uint32_t no; int rc; static uint8_t reply[336]; size_t rs;
 #define CASE(name,expectCalled,expr) called=0; rc=(expr); printf("%-62s rc %-4d reached kernel: %s\n",name,rc,called?"YES":"no"); if((called!=0)!=(expectCalled)){bad=1;puts("   ^ UNEXPECTED");}
 { const uint64_t in[2]={0,1}; no=3; CASE("selector 12 present, flags 1 (Metal 225, 60 Hz)",0,gate(kext,12,in,2,NULL,0,o,&no,NULL,NULL)); }
 { const uint64_t in[2]={0,0}; no=3; CASE("selector 12 present, flags 0",0,gate(kext,12,in,2,NULL,0,o,&no,NULL,NULL)); }
 struct req q; memset(&q,0,sizeof q); q.version=1;q.size=64;q.ticket=7;q.slot=1;
 { const uint64_t op=2; q.reserved0=1; no=0; rs=sizeof reply; CASE("selector 28 DP frame PRESENT, reserved0 = 1 (Metal 225, 160 Hz)",0,gate(kext,28,&op,1,&q,sizeof q,NULL,&no,reply,&rs)); }
 { const uint64_t op=2; q.reserved0=0; no=0; rs=sizeof reply; CASE("selector 28 DP frame PRESENT, reserved0 = 0 (Metal 224 / 226)",1,gate(kext,28,&op,1,&q,sizeof q,NULL,&no,reply,&rs)); }
 { const uint64_t in[3]={0,1,0x101}; no=3; CASE("selector 24, instance 0, slot 1, 0x101 (Metal 226 format note)",1,gate(kext,24,in,3,NULL,0,o,&no,NULL,NULL));
   if(called&&(gsel!=24||gnin!=3||gin[0]!=0||gin[1]!=1||gin[2]!=0x101)){bad=1;puts("   ^ arguments changed on the way");} }
 { const uint64_t in[3]={2,0x21,0}; no=3; CASE("selector 24, instance 2 present (monitor B, as today)",1,gate(kext,24,in,3,NULL,0,o,&no,NULL,NULL)); }
 puts(bad?"FAIL":"PASS"); return bad; }
