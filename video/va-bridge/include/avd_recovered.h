/* SPDX-License-Identifier: MIT
 * Partial x86_64 ABI recovered from the local AMD VA2 binary. NOT a complete
 * Apple SDK. Opaque fields must stay opaque until caller/callee are recovered.
 */
#ifndef N48_AVD_ABI_H
#define N48_AVD_ABI_H
#include <stddef.h>
#include <stdint.h>
struct n48_avd_create {
    uint32_t accelerator_index, unknown04;
    const uint32_t *services;
    uint32_t accelerator_mask, unknown14;
    uint64_t unknown18, unknown20;
};
/* +0 is private state, not a callable vtable slot. Integer addresses preserve
 * the recovered table layout. The VT63 probe exposes only a checked failing
 * CreateDriver and export destruction; other slots are unreachable guards. */
struct n48_avd_api {
    void *private_state;
    uintptr_t create_driver, delete_driver, create_contexts, delete_contexts;
    uintptr_t get_bitstream_info, allocate_bitstream_pool, free_bitstream_pool;
    uintptr_t get_pixel_info, allocate_pixel_pool, free_pixel_pool;
    uintptr_t schedule_commands, query_status, set_context_parameter, get_context_parameter;
    uintptr_t set_driver_parameter, get_driver_parameter;
};
/* GVA 0x598c5d/598c5f and 0x598daf/598db1. Padding is not initialized by GVA. */
struct n48_avd_driver_create {
    uint32_t mask, padding04;
    const struct n48_avd_api *accelerator;
};
typedef int (*n48_avd_create_driver_fn)(void **, const struct n48_avd_driver_create *);
struct n48_avd_caps {
    uint32_t renderer_id, unknown04;
    void *capability_object;
    uint64_t unknown10;
    uint32_t unknown18;
    char driver_name[16];
    uint8_t unknown2c[0x128-0x2c];
};
/* VT63 layouts recovered from AMD setupStaticCoreFunctions (0x10b0155c)
 * and GVA selectors. These declarations are NOT a validated Navi48 capability
 * policy. The live creation probe publishes only an empty root. */
struct n48_avd_format { uint32_t fourcc, layout_bits; };
struct n48_avd_function_cap {
    uint32_t kind, padding04;
    uint64_t subtype;
    uint32_t engine_id, padding14;
    uint64_t bandwidth18, bandwidth20;
    uint32_t input_count;
    struct n48_avd_format inputs[64];
    uint32_t output_count;
    struct n48_avd_format outputs[64];
    const struct n48_avd_function_cap *buddy;
};
struct n48_avd_engine_cap {
    uint32_t id;
    char name[128];
    uint32_t unknown84;
    uint64_t bandwidth88;
    uint32_t unknown90, padding94;
};
struct n48_avd_capability_root {
    uint32_t engine_count, padding04;
    const struct n48_avd_engine_cap *const *engines;
    uint32_t function_count, padding14;
    const struct n48_avd_function_cap *const *functions;
};
struct n48_avd_driver_parameter { uint32_t type, padding04; void *value; };
struct n48_avd_driver_parameter_list {
    uint32_t count, padding04;
    struct n48_avd_driver_parameter *entries;
};
/* type 14 replaces entry.value itself with the capability pointer. It does
 * NOT write that pointer through the previous entry.value. */
struct n48_avd_function_info {
    uint32_t kind, padding04;
    uint64_t subtype;
    uint32_t engine_id, unknown14;
    uint64_t bandwidth18;
    uint32_t width, height;
    struct n48_avd_format input, output;
    struct n48_avd_function_info *buddy;
};
struct n48_avd_context_info {
    uint32_t count, padding04;
    struct n48_avd_function_info **functions;
    void **contexts;
};
struct n48_avd_context_create {
    struct n48_avd_context_info *info;
    const struct n48_avd_capability_root *capabilities;
};
/* Caller AND callee establish these list shells. Command/picture payloads and
 * refcon ownership remain unknown. No functions consume these in this stub. */
struct n48_avd_command;
struct n48_avd_refcon;
struct n48_avd_command_list {
    uint32_t count, unknown04;
    struct n48_avd_command **entries;
};
struct n48_avd_refcon_list {
    uint32_t count, unknown04;
    struct n48_avd_refcon **entries;
};
struct n48_avd_query {
    struct n48_avd_refcon *refcon;
    uint32_t unknown08, mode0c, result10, result14;
};
struct n48_avd_query_list {
    uint32_t count, unknown04;
    struct n48_avd_query *entries;
};
int AVD_CreateAVDAccelerator(struct n48_avd_api **out,
    const struct n48_avd_create *args,struct n48_avd_caps *caps);
int AVD_DestroyAVDAccelerator(struct n48_avd_api *api);
_Static_assert(sizeof(void *)==8,"recovered x86_64 ABI only");
_Static_assert(sizeof(struct n48_avd_create)==0x28,"create span read by VA2");
_Static_assert(sizeof(struct n48_avd_api)==0x88,"VA2 allocation size");
_Static_assert(sizeof(struct n48_avd_driver_create)==0x10,"CreateDriver argument shell");
_Static_assert(offsetof(struct n48_avd_driver_create,accelerator)==8,"CreateDriver accelerator pointer");
_Static_assert(offsetof(struct n48_avd_api,schedule_commands)==0x58,"VA2 table");
_Static_assert(offsetof(struct n48_avd_api,get_driver_parameter)==0x80,"VA2 table");
_Static_assert(sizeof(struct n48_avd_caps)==0x128,"AppleGVA clears this span");
_Static_assert(offsetof(struct n48_avd_caps,driver_name)==0x1c,"VA2 writes driver name here");
_Static_assert(sizeof(struct n48_avd_capability_root)==0x20,"external root excludes C++ vptr");
_Static_assert(offsetof(struct n48_avd_capability_root,functions)==0x18,"GVA root function pointer array");
_Static_assert(sizeof(struct n48_avd_engine_cap)==0x98,"VA2 engine stride");
_Static_assert(offsetof(struct n48_avd_engine_cap,bandwidth88)==0x88,"VA2 engine bandwidth store");
_Static_assert(sizeof(struct n48_avd_function_cap)==0x438,"VA2 function stride");
_Static_assert(offsetof(struct n48_avd_function_cap,input_count)==0x28,"GVA input count");
_Static_assert(offsetof(struct n48_avd_function_cap,inputs)==0x2c,"GVA input formats");
_Static_assert(offsetof(struct n48_avd_function_cap,output_count)==0x22c,"GVA output count");
_Static_assert(offsetof(struct n48_avd_function_cap,outputs)==0x230,"GVA output formats");
_Static_assert(offsetof(struct n48_avd_function_cap,buddy)==0x430,"GVA companion function");
_Static_assert(sizeof(struct n48_avd_driver_parameter)==16,"VA2 parameter entry stride");
_Static_assert(sizeof(struct n48_avd_driver_parameter_list)==16,"GVA parameter list shell");
_Static_assert(sizeof(struct n48_avd_function_info)==0x40,"GVA DeleteContexts clears this span");
_Static_assert(offsetof(struct n48_avd_function_info,width)==0x20,"VA2 context width check");
_Static_assert(offsetof(struct n48_avd_function_info,buddy)==0x38,"GVA function info buddy");
_Static_assert(sizeof(struct n48_avd_context_info)==24,"VA2 count, functions, contexts");
_Static_assert(sizeof(struct n48_avd_context_create)==16,"GVA CreateContexts shell");
_Static_assert(sizeof(struct n48_avd_command_list)==16,"AVD count and pointer");
_Static_assert(offsetof(struct n48_avd_command_list,entries)==8,"AVD list pointer");
_Static_assert(sizeof(struct n48_avd_refcon_list)==16,"AVD output refcon list");
_Static_assert(sizeof(struct n48_avd_query_list)==16,"AVD query list");
_Static_assert(sizeof(struct n48_avd_query)==24,"VA2 query stride");
_Static_assert(offsetof(struct n48_avd_query,result14)==20,"VA2 status write");
#endif
