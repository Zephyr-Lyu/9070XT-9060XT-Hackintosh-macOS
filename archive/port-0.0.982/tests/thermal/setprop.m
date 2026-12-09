// setprop.m: tries IORegistryEntrySetCFProperty on the Navi48 accelerator (the family's setProperties) with a test key, and with -s a full
// PerformanceStatistics dictionary every second for N seconds (to see which keys iStat Menus needs). Needs root for the family to accept.
//   clang -fobjc-arc -O1 -framework Foundation -framework IOKit -o setprop setprop.m
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
int main(int argc, char **argv) { @autoreleasepool {
    io_service_t a = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("Navi48Accelerator"));
    if (!a) { printf("no accelerator\n"); return 1; }
    kern_return_t r = IORegistryEntrySetCFProperty(a, CFSTR("N48SetTest"), (__bridge CFTypeRef)@1);
    printf("test key: 0x%x\n", r);
    if (argc > 2 && !strcmp(argv[1], "-s")) {
        const int secs = atoi(argv[2]);
        for (int i = 0; i < secs; i++) {
            NSDictionary *cur = CFBridgingRelease(IORegistryEntryCreateCFProperty(a, CFSTR("PerformanceStatistics"), kCFAllocatorDefault, 0));
            NSMutableDictionary *d = [cur mutableCopy] ?: [NSMutableDictionary dictionary];
            d[@"Device Utilization %"] = @5; d[@"GPU Core Utilization"] = @5000000; d[@"Device Utilization % at cur p-state"] = @5;
            d[@"Core Clock(MHz)"] = @500; d[@"Memory Clock(MHz)"] = @1250; d[@"Total Power(W)"] = @50; d[@"Fan Speed(%)"] = @30;
            d[@"vramUsedBytes"] = @(1ull << 30); d[@"vramFreeBytes"] = @(15ull << 30); d[@"inUseVidMemoryBytes"] = @(1ull << 30);
            r = IORegistryEntrySetCFProperty(a, CFSTR("PerformanceStatistics"), (__bridge CFTypeRef)d);
            if (i == 0) printf("PerformanceStatistics: 0x%x\n", r);
            sleep(1);
        }
    }
    IOObjectRelease(a);
} return 0; }
