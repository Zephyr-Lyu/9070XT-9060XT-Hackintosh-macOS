/* SPDX-License-Identifier: MIT
 * Navi48 AVD driver (reviewer-written, 16 Nov 2026): the AppleGVA "AVD"
 * accelerator table for H.264 decode on the Navi48 kernel VCN service.
 *
 * ABI facts below were read from the local AMD VA2 driver (class / method
 * names are its own symbols) and from AppleGVA's callers.
 *
 * Capability root (AvdCapability+8): {u32 engines; engine**; u32 functions; function**}
 *   engine  0x98: id+0 (4 = "vcn0 engine", 1 = "graphics engine"), name+4,
 *                 bandwidth+0x88, load percent+0x90
 *   function 0x438: kind+0, subtype+8, engine id+0x10, max bandwidth+0x18,
 *                 available bandwidth+0x20 (= max*(100-load)/100), input
 *                 formats +0x28/+0x2c, output formats +0x22c/+0x230, buddy+0x430
 *   kinds: 1 decode (subtype 8 = H.264, 0x400 HEVC, ...), 0x10 picture target /
 *          post process (subtype 1 on the decoder engine: a no-op command that
 *          carries the output IOSurface; 0x20 on the graphics engine: NV12->2vuy),
 *          2 graphics processing, 0x20 encode, 0x80 decode+process chain.
 *   H.264 decode record: kind 1 / subtype 8, in {'rawb',1}, out {'NV12',1},
 *          buddy = kind 0x10 / subtype 1 with NV12 in and out.
 * Bandwidth unit: GetDecoderBandwidthLimit returns units of 0x5a000 (368640).
 *
 * AVD_FunctionInfo 0x40: kind+0, subtype+8, engine+0x10, +0x18, width+0x20,
 *          height+0x24, input fourcc+0x28, output fourcc+0x30, next+0x38
 * CreateDriver(void **out, {u32 mask; api*}) -> 0
 * CreateContexts(drv, {info*; root* out}), info = {u32 n; FunctionInfo**; void **ctx out}
 * DeleteContexts(drv, {u32 n; void **ctx})
 * GetBitstreamBufferInfo(drv, info): kind+0 (1/2/0x80), +0xc == 1 -> 1;
 *          out +0x1c = 0x40, +0x20 = 0x80, +0x24..+0x2f = 0, +0x30 = 0x80
 * AllocateBitstreamBufferPool(drv, {type+0 (0/0x16 -> pool 0, 5 -> pool 1),
 *          size+8, count+0x14 (1..32), void **cpu addresses out +0x18})
 * FreeBitstreamBufferPool(drv, u32 type)
 * GetPixelBufferInfo(drv, {kind+0, subtype+4, +0xc, width+0x10, height+0x14,
 *          fourcc+0x18, planes+0x20, u32 *w+0x28, u32 *h+0x30, u32 *pitch+0x38,
 *          u32 *align+0x40}): NV12: w, (h+15)&~15, pitch = w up to 256, 256;
 *          plane 1: w/2, h16/2, same pitch
 * AllocatePixelBufferPool(drv, {type+0 (0xe/0x1b), a+8, b+0xc (bytes = a*b),
 *          count+0x10, entries+0x18 (0x38 each; entry+0x30 -> void **address out)})
 * FreePixelBufferPool(drv, u32 type)
 * ScheduleAVDCommands(drv, {u32 n; cmd**}, {u32 n; refcon** out}): counts equal;
 *          a refcon is written for every command.
 *   AVD_CmdInfo: kind+0, subtype+8, context+0x18, payload+0x20,
 *          dependency cmd+0x28, target cmd+0x30
 *   H.264 payload: SPS*+0x260 (mbs_w-1 +0x828, map_h-1 +0x82c, frame_mbs_only
 *          +0x830), PPS*+0x268, bitstream pool type+0x270 / index+0x274,
 *          slice count+0x278, slice pointer array+0x288, +0x290, status arrays
 *          +0x298 / +0x2a0
 *   output IOSurface: cmd+0x30 -> +0x20 -> +0x10
 * QueryAVDCommandStatus(drv, {u32 n; entries}), entry 24 bytes: refcon+0,
 *          mode+0xc, result+0x10, status+0x14. mode != 0 (wait): {1, status}
 *          (0 ok; decode errors map to 5/6/7/4/1, default 3); mode 0 (poll):
 *          {1,0} finished, {2,0} still running.
 * SetContextParameter / GetContextParameter(drv, {u32 n; entries 0x30}):
 *          kind+0, subtype+8, context+0x18, selector+0x20, data+0x28.
 *          GET kind 1 selector 11: 28 bytes {12 bytes config, min w, min h,
 *          max w, max h}. SET selectors 2/3/7 = picture decode parameters.
 * SetDriverParameter(drv, {u32 n; {u32 type; void *value}}): 1 window
 *          connection {u64; u32}, 13 decoder bandwidth limit {u32}; other -> 1
 * GetDriverParameter: 1 -> writes {u64; u32} through value; 14 -> REPLACES
 *          value with the capability root; 13 -> *(u32*)value = limit;
 *          9 -> {kind; subtype; engine; u32 bandwidth out}; other -> 1
 */
#pragma once
#include "avd_recovered.h"
#include <stdint.h>

int n48avd_publish(struct n48_avd_api **out, struct n48_avd_caps *caps, int real_decode);
int n48avd_destroy(struct n48_avd_api *api);
void n48avd_verbose(int on);
void n48t(const char *format, ...) __attribute__((format(printf, 1, 2)));
void n48b(const char *tag, uintptr_t address, size_t bytes);
