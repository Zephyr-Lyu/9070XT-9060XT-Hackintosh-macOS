#pragma once
#include <stdint.h>

class Navi48Bringup;
namespace n48captureboot {
struct Board {
    uint32_t vendor{},device{},revision{},subvendor{},subdevice{};
    // 0.1.6: as 0.0.981 (rc4k, read from its binary): the reference RX 9070 XT board, OR any Navi 44 (0x7590: the tester step's own SMU identity,
    // kernel_smu_704_boot.inc). 0.1.4 / 0.1.5 had only the first half: every RX 9060 XT stopped at SMUInit ("refused before the mailbox").
    // 0.1.89: every Navi 48 board (1002:7550 / 1002:7551), whatever its maker, revision or subsystem. Until 0.1.88 only the reference board
    // (PowerColor 148c:2435, revision c0) passed: every other RX 9070 / 9070 XT stopped at SMUInit (0xe00002d8) without a word in the log,
    // found on an XFX card (1eae:8811) whose firmware is the same PMFW 0x685000 / driver interface 0x33. What the private SMU start may do
    // is decided by the firmware identity in smu_704_setup (PMFW, driver interface, GC revision, SCPM value), not by the board maker.
    bool valid() const { return vendor==0x1002 && (device==0x7550 || device==0x7551 || device==0x7590); }
};
enum class Phase : uint32_t { New, Starting, Pinned, Published, PinnedPublished, Closing };
class Gate {
    uint32_t phase{uint32_t(Phase::New)},cancelled{},closing{},unsafe{};
    uintptr_t owner{},device{};
public:
    bool begin(uintptr_t thread) {
        if (!thread) return false;
        uint32_t old=uint32_t(Phase::New);
        if (!__atomic_compare_exchange_n(&phase,&old,uint32_t(Phase::Starting),false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
        __atomic_store_n(&owner,thread,__ATOMIC_RELEASE);
        return true;
    }
    bool pin(uintptr_t thread,const void *dev,const Board &board) {
        if (!dev || !board.valid() || !thread || __atomic_load_n(&owner,__ATOMIC_ACQUIRE)!=thread ||
            __atomic_load_n(&cancelled,__ATOMIC_ACQUIRE)) return false;
        // One startup owner writes device; the successful phase CAS publishes it.
        if (__atomic_load_n(&phase,__ATOMIC_ACQUIRE)!=uint32_t(Phase::Starting)) return false;
        __atomic_store_n(&device,reinterpret_cast<uintptr_t>(dev),__ATOMIC_RELEASE);
        uint32_t old=uint32_t(Phase::Starting);
        return __atomic_compare_exchange_n(&phase,&old,uint32_t(Phase::Pinned),false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    }
    bool current(uintptr_t thread,const void *dev) const {
        return thread && __atomic_load_n(&phase,__ATOMIC_ACQUIRE)==uint32_t(Phase::Pinned) &&
            __atomic_load_n(&owner,__ATOMIC_ACQUIRE)==thread &&
            __atomic_load_n(&device,__ATOMIC_ACQUIRE)==reinterpret_cast<uintptr_t>(dev) &&
            !__atomic_load_n(&cancelled,__ATOMIC_ACQUIRE);
    }
    void cancel() { __atomic_store_n(&cancelled,1u,__ATOMIC_RELEASE); }
    // 0.1.29 (S3 resume, NVRAM navi48-s3=1 boots only): after a system sleep the card is as at a cold power-on and the driver runs
    // its start again on one thread; the gate goes back to Starting for that thread (the same device). Refused once closing or unsafe.
    bool rearmForResume(uintptr_t thread) {
        if (!thread || __atomic_load_n(&closing,__ATOMIC_ACQUIRE) || __atomic_load_n(&unsafe,__ATOMIC_ACQUIRE)) return false;
        __atomic_store_n(&owner,thread,__ATOMIC_RELEASE);
        __atomic_store_n(&phase,uint32_t(Phase::Starting),__ATOMIC_RELEASE);
        __atomic_store_n(&cancelled,0u,__ATOMIC_RELEASE);
        return true;
    }
    void quarantine() { __atomic_store_n(&unsafe,1u,__ATOMIC_RELEASE);cancel(); }
    bool closeForTeardown() {
        __atomic_store_n(&closing,1u,__ATOMIC_RELEASE);
        cancel();
        auto old=__atomic_load_n(&phase,__ATOMIC_ACQUIRE);
        for (;;) {
            if (old==uint32_t(Phase::Pinned) || old==uint32_t(Phase::PinnedPublished)) return false;
            if (old==uint32_t(Phase::Closing)) return true;
            if (__atomic_compare_exchange_n(&phase,&old,uint32_t(Phase::Closing),false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return true;
        }
    }
    bool publish(uintptr_t thread) {
        if (__atomic_load_n(&owner,__ATOMIC_ACQUIRE)!=thread) return false;
        uint32_t old=uint32_t(Phase::Starting);
        if (__atomic_compare_exchange_n(&phase,&old,uint32_t(Phase::Published),false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return true;
        old=uint32_t(Phase::Pinned);
        return __atomic_compare_exchange_n(&phase,&old,uint32_t(Phase::PinnedPublished),false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    }
    bool publicAccess() const {
        const auto p=__atomic_load_n(&phase,__ATOMIC_ACQUIRE);
        return (p==uint32_t(Phase::Published) || p==uint32_t(Phase::PinnedPublished)) &&
            !__atomic_load_n(&closing,__ATOMIC_ACQUIRE) && !__atomic_load_n(&unsafe,__ATOMIC_ACQUIRE);
    }
    // Published diagnostic mappings were pinned with the exact board before
    // startup and remain retained until reboot, including after cancellation.
    // Runtime sampling gets no startup-policy authority from this predicate.
    bool pinnedReadCurrent(const void *dev) const {
        return dev && __atomic_load_n(&phase,__ATOMIC_ACQUIRE)==uint32_t(Phase::PinnedPublished) &&
            __atomic_load_n(&device,__ATOMIC_ACQUIRE)==reinterpret_cast<uintptr_t>(dev) &&
            !__atomic_load_n(&cancelled,__ATOMIC_ACQUIRE) && !__atomic_load_n(&closing,__ATOMIC_ACQUIRE) &&
            !__atomic_load_n(&unsafe,__ATOMIC_ACQUIRE);
    }
};
class ReadTicket {
    friend class ::Navi48Bringup;
    const Gate &gate;const void *device;uintptr_t startupThread{};
    ReadTicket(const Gate &g,const void *d,uintptr_t t=0):gate(g),device(d),startupThread(t){}
public:
    ReadTicket(const ReadTicket&)=delete;
    ReadTicket &operator=(const ReadTicket&)=delete;
    // The explicit startup form is confined to its owning thread and ceases
    // to work at publication. The ordinary public form still requires
    // PinnedPublished; neither form grants arbitrary SMU policy authority.
    bool current(const void *d,uintptr_t thread=0) const {
        return d==device && (startupThread ?
            thread==startupThread && gate.current(thread,d) : gate.pinnedReadCurrent(d));
    }
};
class Ticket {
    friend class ::Navi48Bringup;
    const Gate &gate;
    const void *device;
    uintptr_t owner;
    Ticket(const Gate &g,const void *d,uintptr_t t):gate(g),device(d),owner(t){}
public:
    Ticket(const Ticket&)=delete;
    Ticket &operator=(const Ticket&)=delete;
    bool current(const void *d,uintptr_t t) const { return device==d && owner==t && gate.current(t,d); }
};
class StartScope {
    Gate &gate;uintptr_t thread;bool started,finished{};
public:
    StartScope(Gate &g,uintptr_t t):gate(g),thread(t),started(g.begin(t)){}
    ~StartScope(){if(started && !finished)gate.closeForTeardown();}
    explicit operator bool()const{return started;}
    bool publish(){finished=started && gate.publish(thread);return finished;}
    StartScope(const StartScope&)=delete;
};
}
