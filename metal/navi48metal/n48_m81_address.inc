/* M81: populated only by Metal 4 clients asking for a real public GPU address.
 * Weak values do not extend lifetimes; snapshots/recordings retain successful
 * lookups. Real addresses can be recycled by Vulkan (unlike synthetic tokens). */
#include "n48_m81.h"
static NSMapTable *n48_m81_addresses(void) {
    static NSMapTable *map; static dispatch_once_t once;
    dispatch_once(&once,^{map=[NSMapTable strongToWeakObjectsMapTable];});return map;
}
static uint64_t n48_m81_export_address(id resource,uint64_t address) {
    NSMapTable *map=n48_m81_addresses();
    @synchronized(map){
        // Identity in the key preserves distinct live placement aliases. Never
        // guess which object a numeric address means when two spans overlap.
        [map setObject:resource forKey:@[@(address),@((uintptr_t)(__bridge void *)resource)]];
    }return address;
}
static N48Buffer *n48_m81_lookup_address(uint64_t address,uint64_t length,id device,uint64_t *offset) {
    NSMapTable *map=n48_m81_addresses();
    @synchronized(map){
        N48Buffer *found=nil;uint64_t foundOffset=0;
        for(NSArray *key in map){
            N48Buffer *buffer=[map objectForKey:key];uint64_t delta=0;
            if(buffer && [buffer device]==device && n48m81_span([key[0] unsignedLongLongValue],[buffer length],address,length,&delta)) {
                if(found && found!=buffer)return nil;
                found=buffer;foundOffset=delta;
            }
        }
        if(found && offset)*offset=foundOffset;
        return found;
    }
}
