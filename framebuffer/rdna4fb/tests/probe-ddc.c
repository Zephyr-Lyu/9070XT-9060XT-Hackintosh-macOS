// REVIEWER ONLY: compile here; run only on the machine under test.
// clang -arch x86_64 -Wall -Wextra tests/probe-ddc.c -framework IOKit \
//   -framework CoreFoundation -o build/probe-ddc
// ./build/probe-ddc [bus-index] [simple|ddcci]
// Reads VCP 0x10; sends no Set VCP command. Matches only RDNA4FB + ASUS XG27UCS.
#include <IOKit/IOKitLib.h>
#include <IOKit/graphics/IOGraphicsLib.h>
#include <IOKit/i2c/IOI2CInterface.h>
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach_time.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int number(CFDictionaryRef d,CFStringRef key) {
    int value=-1;
    CFTypeRef n=d?CFDictionaryGetValue(d,key):NULL;
    if(n && CFGetTypeID(n)==CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)n,kCFNumberIntType,&value);
    return value;
}
int main(int argc,char **argv) {
    char *end=NULL;
    unsigned long bus=argc>1?strtoul(argv[1],&end,10):0;
    if(argc>3 || (argc>1 && (!*argv[1] || *end || bus>255)) ||
       (argc>2 && strcmp(argv[2],"simple") && strcmp(argv[2],"ddcci"))) {
        fprintf(stderr,"usage: %s [bus-index 0..255] [simple|ddcci]\n",argv[0]);return 2;
    }
    io_iterator_t iterator=IO_OBJECT_NULL;
    kern_return_t kr=IOServiceGetMatchingServices(kIOMainPortDefault,IOServiceMatching("RDNA4FB"),&iterator);
    if(kr!=KERN_SUCCESS) {fprintf(stderr,"match: 0x%08x\n",kr);return 1;}
    io_service_t fb=IO_OBJECT_NULL,candidate;
    while((candidate=IOIteratorNext(iterator))) {
        CFDictionaryRef info=IODisplayCreateInfoDictionary(candidate,0);
        int vendor=number(info,CFSTR(kDisplayVendorID)),product=number(info,CFSTR(kDisplayProductID));
        if(info) CFRelease(info);
        printf("RDNA4FB display vendor=0x%04x product=0x%04x\n",vendor,product);
        if(vendor==0x06b3 && product==0x2754) {fb=candidate;break;}
        IOObjectRelease(candidate);
    }
    IOObjectRelease(iterator);
    if(!fb) {fprintf(stderr,"No matching RDNA4FB ASUS XG27UCS; no requests sent.\n");return 1;}
    IOItemCount count=0;
    kr=IOFBGetI2CInterfaceCount(fb,&count);
    printf("IOFBGetI2CInterfaceCount: 0x%08x, count=%u\n",kr,(unsigned)count);
    if(kr!=KERN_SUCCESS || bus>=count) {IOObjectRelease(fb);return 1;}
    io_service_t interface=IO_OBJECT_NULL;
    kr=IOFBCopyI2CInterfaceForBus(fb,(IOOptionBits)bus,&interface);
    IOObjectRelease(fb);
    if(kr!=KERN_SUCCESS) {fprintf(stderr,"copy bus: 0x%08x\n",kr);return 1;}
    IOI2CConnectRef connect=NULL;
    kr=IOI2CInterfaceOpen(interface,0,&connect);
    IOObjectRelease(interface);
    if(kr!=KERN_SUCCESS) {fprintf(stderr,"open: 0x%08x\n",kr);return 1;}
    uint8_t send[]={0x51,0x82,0x01,0x10,0xac},reply[11]={0};
    mach_timebase_info_data_t timebase;
    if(mach_timebase_info(&timebase)!=KERN_SUCCESS || !timebase.numer) {
        IOI2CInterfaceClose(connect,0);return 1;
    }
    IOI2CRequest request={0};
    request.sendTransactionType=kIOI2CSimpleTransactionType;
    request.replyTransactionType=argc>2 && !strcmp(argv[2],"ddcci")?
        kIOI2CDDCciReplyTransactionType:kIOI2CSimpleTransactionType;
    request.sendAddress=0x6e;request.replyAddress=0x6f;
    request.sendBuffer=(vm_address_t)(uintptr_t)send;request.sendBytes=sizeof(send);
    request.replyBuffer=(vm_address_t)(uintptr_t)reply;request.replyBytes=sizeof(reply);
    request.minReplyDelay=(40000000ull*timebase.denom+timebase.numer-1)/timebase.numer;
    kr=IOI2CSendRequest(connect,0,&request);
    printf("IOI2CSendRequest: 0x%08x; transaction: 0x%08x; sent=%u received=%u\n",
        kr,request.result,request.sendBytes,request.replyBytes);
    unsigned n=request.replyBytes<sizeof(reply)?request.replyBytes:(unsigned)sizeof(reply);
    printf("raw reply:");for(unsigned i=0;i<n;++i)printf(" %02x",reply[i]);puts("");
    uint8_t checksum=0x50;for(unsigned i=0;i<n;++i)checksum^=reply[i];
    int valid=kr==KERN_SUCCESS && request.result==kIOReturnSuccess && n==11 &&
        reply[0]==0x6e && reply[1]==0x88 && reply[2]==0x02 && reply[3]==0 && reply[4]==0x10 && !checksum;
    if(valid)printf("brightness: current=%u max=%u\n",(reply[8]<<8)|reply[9],(reply[6]<<8)|reply[7]);
    else fprintf(stderr,"No valid successful 11-byte VCP 0x10 reply (checksum XOR=0x%02x).\n",checksum);
    kr=IOI2CInterfaceClose(connect,0);
    if(kr!=KERN_SUCCESS)fprintf(stderr,"close: 0x%08x\n",kr);
    return valid && kr==KERN_SUCCESS?0:1;
}
