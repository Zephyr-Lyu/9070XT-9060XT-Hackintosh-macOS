/* M99 declarations; called only by resource export or AS operations. */
#include "n48_m4as99_policy.h"
static uint64_t n48_m99_as_id(id);
static id n48_m99_as_lookup(uint64_t,id);
static void n48_m99_as_publish(id,id);
static id n48_m99_instance_descriptor(id,id,NSString **);
static id n48_m99_instance_plan(id,id,BOOL,id,NSString **);
API_AVAILABLE(macos(26.0))
@interface N48M99Instances : MTLInstanceAccelerationStructureDescriptor {
@public id input; N48Buffer *records,*countBuffer; uint64_t recordOffset,countOffset;
    NSUInteger maximum,stride; BOOL indirect,row;
}
@end
@implementation N48M99Instances
- (id)copyWithZone:(NSZone *)zone {
    (void)zone;N48M99Instances *d=[N48M99Instances new];d->input=[input copy];d->records=records;d->countBuffer=countBuffer;
    d->recordOffset=recordOffset;d->countOffset=countOffset;d->maximum=maximum;d->stride=stride;d->indirect=indirect;d->row=row;d.usage=self.usage;return d;
}
@end
/* M100 internal plan carrier uses the existing M4-only plan dispatch. The
 * returned N48RTPlan is primitive; no public instance descriptor is exposed. */
static id n48_m100_geometry_plan(id,id,BOOL,id,NSString **);
API_AVAILABLE(macos(26.0))
@interface N48M100Geometry : N48M99Instances {
@public MTLPrimitiveAccelerationStructureDescriptor *geometryDescriptor; NSArray *matrices;
}
@end
@implementation N48M100Geometry
- (id)copyWithZone:(NSZone *)zone {
    (void)zone;N48M100Geometry *d=[N48M100Geometry new];d->geometryDescriptor=[geometryDescriptor copy];d->matrices=[matrices copy];d.usage=self.usage;return d;
}
@end

static void n48_m102_as_build(id,id,id,id,NSUInteger,id);
static void n48_m102_as_observe(id);
static const char n48_m102_plan_key;
API_AVAILABLE(macos(26.0))
@interface N48M102RepairInstances : N48M99Instances {
@public id plan,previous,replacement;
}
@end
@implementation N48M102RepairInstances
- (id)copyWithZone:(NSZone *)zone {(void)zone;N48M102RepairInstances *d=[N48M102RepairInstances new];d->plan=plan;d->previous=previous;d->replacement=replacement;d.usage=self.usage;return d;}
@end
static id n48_m102_as_repair_plan(id,id,BOOL,id,NSString **);
static void n48_m102_as_refit(id,id,id,id,id,NSUInteger,NSUInteger,id);

static void n48_m104_as_copy(id,id,BOOL,id,id);
