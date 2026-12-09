// Read-only: EDID blocks 0..3 of the display behind AMDRDNA4FB via its IOI2C interface (DDC 0x50, segment 0x30).
#include <IOKit/IOKitLib.h>
#include <IOKit/i2c/IOI2CInterface.h>
#include <IOKit/graphics/IOGraphicsLib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
static IOReturn rd(IOI2CConnectRef c, int block, uint8_t *out) {
    IOI2CRequest r; memset(&r,0,sizeof r);
    uint8_t off = (uint8_t)((block & 1) * 128);
    r.commFlags = 0;
    r.sendAddress = 0xA0; r.sendTransactionType = kIOI2CSimpleTransactionType;
    r.sendBuffer = (vm_address_t)&off; r.sendBytes = 1;
    r.replyAddress = 0xA1; r.replyTransactionType = kIOI2CSimpleTransactionType;
    r.replyBuffer = (vm_address_t)out; r.replyBytes = 128;
    if (block >= 2) { fprintf(stderr,"segment reads not done\n"); return kIOReturnUnsupported; }
    IOReturn e = IOI2CSendRequest(c, 0, &r);
    if (e) return e;
    return r.result;
}
int main(void) {
    io_service_t fb = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceNameMatching("AMDRDNA4FB"));
    if (!fb) { fprintf(stderr,"no AMDRDNA4FB\n"); return 1; }
    IOItemCount n=0; IOFBGetI2CInterfaceCount(fb,&n); fprintf(stderr,"i2c buses: %u\n",(unsigned)n);
    io_service_t iface=0; IOReturn e=IOFBCopyI2CInterfaceForBus(fb,0,&iface);
    if (e) { fprintf(stderr,"copy iface 0x%x\n",e); return 1; }
    IOI2CConnectRef c=0; e=IOI2CInterfaceOpen(iface,0,&c);
    if (e) { fprintf(stderr,"open 0x%x\n",e); return 1; }
    for (int b=0;b<2;b++) {
        uint8_t buf[128]; memset(buf,0,sizeof buf);
        e=rd(c,b,buf);
        fprintf(stderr,"block %d: 0x%x\n",b,e);
        if (!e) { for(int i=0;i<128;i++) printf("%02x",buf[i]); printf("\n"); }
        usleep(50000);
    }
    IOI2CInterfaceClose(c,0);
    return 0;
}
