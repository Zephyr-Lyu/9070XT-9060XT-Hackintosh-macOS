#pragma once
#include <stdint.h>
// Host-only paired presentation engine. No production include or hardware adapter.
// Caller serializes all methods with the primary mode/presentation owner lock.
// B owns a qualified OTG0 group update lock covering HUBP0+3; two independent
// HUBP locks are NOT a substitute. All B operations are bounded.
// A reservation pins BOTH current and new buffers and excludes free/reuse.
// No error, shutdown or poll restores a mode, clears a fault, or changes clocks.
namespace n48dppair {
enum class Result : uint8_t { Refused, Pending, Complete, Faulted };
enum class Fault : uint8_t { None, Lock, Address0, Address3, Commit, Readback, Mismatch, Timeout, Closed };
struct Sample { bool valid, pending0, pending3; uint64_t address0, address3, frame, earliest0, earliest3; };
struct Buffer { uint64_t address, bytes; uint32_t pitch, width, height; };
inline bool valid(const Buffer &b) {
    return b.address && !(b.address & 255) && b.address < (1ull<<48) &&
        b.width==3840 && b.height==2160 && b.pitch>=3840 && b.pitch<=16384 &&
        b.bytes >= ((uint64_t(b.height)-1)*b.pitch+b.width)*4 &&
        b.bytes <= (1ull<<48)-b.address;
}
template<class B> class Present {
 B &b; bool blocked=false, pending=false, closed=false;
 uint64_t next=0, deadline=0, after_frame=0, sequence=0;
 Fault first=Fault::None;
 Result fail(Fault f) { if(first==Fault::None)first=f; blocked=true; b.record(first); return Result::Faulted; }
public:
 explicit Present(B &backend):b(backend){}
 Fault fault()const{return first;}
 bool has_pending()const{return pending;}
 // Qualified means same-boot route/lock/format/pair ownership proven, not a user toggle.
 Result submit(const Buffer &buf,uint64_t now,uint64_t timeout) {
    if(blocked || closed)return Result::Faulted;
    if(pending || !valid(buf) || !timeout || timeout>1000 || now>UINT64_MAX-timeout || !b.qualified())return Result::Refused;
    if(!b.reserve_pair(buf.address,buf.bytes))return Result::Refused; // no IO, failure retains no new pin
    // Everything beyond this boundary is potentially mutating: retain reservation on failure.
    if(!b.lock_group0())return fail(Fault::Lock);
    after_frame=b.frame0();
    next=buf.address;deadline=now+timeout;pending=true;
    if(!b.stage_address(0,next))return fail(Fault::Address0); // HIGH then LOW, non-immediate, under group lock
    if(!b.stage_address(3,next))return fail(Fault::Address3); // SAME base; viewport selects right half
    if(!b.commit_group0())return fail(Fault::Commit); // single qualified latch boundary, never pipe2
    return Result::Pending;
 }
 Result poll(uint64_t now) {
    if(blocked || closed)return Result::Faulted;
    if(!pending)return Result::Refused;
    Sample s=b.sample_pair(); // coherent/bounded observation including frame progression
    if(!s.valid)return fail(Fault::Readback);
    if(!s.pending0 && !s.pending3 && s.frame>after_frame) {
        if(s.address0!=next || s.address3!=next)return fail(Fault::Mismatch);
        // EARLIEST_INUSE can lag the accepted address by part of a frame.
        // Do not release old storage until BOTH fetch engines have moved.
        if(s.earliest0!=next || s.earliest3!=next) {
            if(now>=deadline)return fail(Fault::Timeout);
            return Result::Pending;
        }
        // A completed pair is the ONLY retirement boundary. Not merely a programmed address.
        b.retire_previous_pair(next,++sequence);pending=false;return Result::Complete;
    }
    if(now>=deadline)return fail(Fault::Timeout);
    return Result::Pending;
 }
 void shutdown(){closed=true;if(pending && !blocked)fail(Fault::Closed);} // no unlock/unpin/restore/write
};
}
