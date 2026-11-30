// Included in the same TU and namespace as the one shared SMU lock.
struct ClockCaptureTrySequence {
    bool held=false;
    ClockCaptureTrySequence() {
        IOLock *lock=gSmuLock;
        if (!lock || __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)==current_thread() || !IOLockTryLock(lock))return;
        if (gSmuDepth || __atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=nullptr) {
            IOLockUnlock(lock);return;
        }
        __atomic_store_n(&gSmuOwner,current_thread(),__ATOMIC_RELEASE);
        gSmuDepth=1;held=true;
    }
    ~ClockCaptureTrySequence(){if(held)smu_lock_exit();}
    ClockCaptureTrySequence(const ClockCaptureTrySequence&)=delete;
};
struct BootClockCaptureIO : ClockCaptureIO {
    const n48captureboot::Ticket &ticket;
    BootClockCaptureIO(const DeviceContext &dev,bool held,const n48captureboot::Ticket &t)
        :ClockCaptureIO(dev,held),ticket(t){}
    bool admitted() const {
        return ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread())) && ClockCaptureIO::admitted();
    }
};
bool smu_capture_at_boot(const DeviceContext &dev,const n48captureboot::Ticket &ticket) {
    if (!ticket.current(&dev,reinterpret_cast<uintptr_t>(current_thread())))return false;
    ClockCaptureTrySequence sequence;
    BootClockCaptureIO io(dev,sequence.held,ticket);
    return n48capture::acquire_once(io,gClockCaptureReport);
}
bool smu_copy_boot_capture(n48capture::Report *out) {
    return smu_clock_capture_candidate_copy(out);
}
