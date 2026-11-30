#include "record.h"
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach/mach_time.h>
#include <os/log.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

static enum n48_record_mode mode;
static os_log_t logger;
static uint64_t load_id;
static _Atomic uint64_t sequence;
static _Atomic int file_disabled;
static _Atomic int file_warning;

static const char *mode_name(void) {
    switch (mode) {
    case N48_RECORD_CREATE: return "create";
    case N48_RECORD_DECODE: return "decode";
    case N48_RECORD_CAPTURE: return "capture";
    default: return "off";
    }
}
static const char *effective_name(void) {
    return mode == N48_RECORD_CREATE ? "driver_probe" : "capture";
}

__attribute__((constructor))
static void record_load(void) {
    /* O_NONBLOCK also prevents a hostile FIFO from stalling the loader.
     * A symlink/directory is not a switch file. No log is opened while OFF. */
    struct stat st;
    if (lstat(N48_RECORD_SWITCH_PATH, &st) || !S_ISREG(st.st_mode)) return;
    mode = N48_RECORD_CAPTURE;
    int fd = open(N48_RECORD_SWITCH_PATH, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd >= 0) {
        char value[64] = {0};
        if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size >= 0 && st.st_size < (off_t)sizeof value) {
            ssize_t got = pread(fd, value, sizeof value - 1, 0);
            if (got >= 0 && got == st.st_size && !memchr(value, 0, (size_t)got)) {
                size_t n = (size_t)got, start = 0;
                while (n && (value[n-1] == ' ' || value[n-1] == '\n' || value[n-1] == '\r' || value[n-1] == '\t')) --n;
                while (start < n && (value[start] == ' ' || value[start] == '\n' || value[start] == '\r' || value[start] == '\t')) ++start;
                value[n] = 0;
                if (!strcmp(value + start, "create")) mode = N48_RECORD_CREATE;
                else if (!strcmp(value + start, "decode")) mode = N48_RECORD_DECODE;
            }
        }
        close(fd);
    }
    load_id = mach_absolute_time();
    logger = os_log_create("com.navi48.va", "record");
    os_log_error(logger, "VT63 recorder latched: requested=%{public}s effective=%{public}s; os_log primary, file best effort",
                 mode_name(), effective_name());
}

enum n48_record_mode n48_record_mode(void) { return mode; }

/* 0.5.6: the readable regions this thread saw in the last 2 ms. A decode call reads a few kilobytes of the caller's structures in pieces;
 * each piece asked the kernel for the region again (two system calls per piece, 0.6 ms a picture). Only READS use the memory: a read
 * still goes through mach_vm_read_overwrite, which fails cleanly when the memory has gone since; a write is always checked afresh. */
#include <time.h>
static _Thread_local struct { mach_vm_address_t base, end; uint64_t at; } seen[4];
static _Thread_local unsigned seen_next;
static int seen_readable(uintptr_t address, size_t bytes) {
    if (!address || !bytes || bytes > N48_RECORD_DUMP_MAX || bytes > UINTPTR_MAX - address) return 0;
    const uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    for (unsigned i = 0; i < 4; i++)
        if (seen[i].end && now - seen[i].at < 2000000u && seen[i].base <= address && address + bytes <= seen[i].end) return 1;
    return 0;
}
static int accessible(uintptr_t address, size_t bytes, vm_prot_t need) {
    if (!address || !bytes || bytes > N48_RECORD_DUMP_MAX || bytes > UINTPTR_MAX - address) return 0;
    mach_vm_address_t cursor = address, end = address + bytes;
    /* 512 bytes normally cross at most two pages. Never walk an unbounded map. */
    for (unsigned region = 0; cursor < end && region < 4; ++region) {
        mach_vm_address_t base = cursor;
        mach_vm_size_t size = 0;
        vm_region_basic_info_data_64_t info = {0};
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object = MACH_PORT_NULL;
        kern_return_t kr = mach_vm_region(mach_task_self(), &base, &size,
            VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &object);
        if (object != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), object);
        if (kr || count != VM_REGION_BASIC_INFO_COUNT_64 || base > cursor ||
            !size || size > UINT64_MAX - base || base + size <= cursor ||
            (info.protection & need) != need) return 0;
        if (need == VM_PROT_READ) { seen[seen_next & 3] = (__typeof__(seen[0])){ base, base + size, clock_gettime_nsec_np(CLOCK_UPTIME_RAW) }; seen_next++; }
        cursor = base + size < end ? base + size : end;
    }
    return cursor == end;
}

int n48_vm_read(uintptr_t address, void *copy, size_t bytes) {
    if (!copy || bytes > N48_RECORD_DUMP_MAX) return 0;
    memset(copy, 0, bytes);
    if (!seen_readable(address, bytes) && !accessible(address, bytes, VM_PROT_READ)) return 0;
    mach_vm_size_t got = 0;
    kern_return_t kr = mach_vm_read_overwrite(mach_task_self(), address, bytes,
        (mach_vm_address_t)(uintptr_t)copy, &got);
    if (!kr && got == bytes) return 1;
    /* A partial copy is not evidence that the whole layout was readable. */
    memset(copy, 0, bytes);
    return 0;
}

int n48_vm_write(uintptr_t address, const void *copy, size_t bytes) {
    if (!copy || !accessible(address, bytes, VM_PROT_WRITE)) return 0;
    /* The second kernel check handles protection/unmapping races. Never store
     * through an external pointer after merely checking its region. */
    return mach_vm_write(mach_task_self(), address,
        (vm_offset_t)(uintptr_t)copy, (mach_msg_type_number_t)bytes) == KERN_SUCCESS;
}

static void append(struct n48_record *r, const char *format, ...) {
    if (!r->active || r->bad) return;
    va_list ap;
    va_start(ap, format);
    int n = vsnprintf(r->line + r->used, sizeof r->line - r->used, format, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof r->line - r->used) { r->bad = 1; return; }
    r->used += (size_t)n;
}

/* Names/notes are source constants. Restrict their alphabet anyway so the log
 * cannot acquire invalid JSON if a future entry passes arbitrary text. */
static const char *token(const char *s) {
    if (!s) return "invalid";
    for (size_t i = 0; i < 96; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!c) return s;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-')) return "invalid";
    }
    return "invalid";
}

void n48_record_begin(struct n48_record *r, const char *call, const uintptr_t *args, unsigned count) {
    memset(r, 0, sizeof *r);
    if (!mode) return;
    r->active = 1;
    r->seq = atomic_fetch_add_explicit(&sequence, 1, memory_order_relaxed) + 1;
    if (count > 6) { r->bad = 1; return; }
    append(r, "{\"v\":1,\"pid\":%d,\"load\":\"%016" PRIx64 "\",\"seq\":%" PRIu64
        ",\"call\":\"%s\",\"requested\":\"%s\",\"effective\":\"%s\",\"args\":[",
        getpid(), load_id, r->seq, token(call), mode_name(), effective_name());
    for (unsigned i = 0; i < count; ++i)
        append(r, "%s\"0x%016" PRIxPTR "\"", i ? "," : "", args[i]);
    append(r, "],\"dumps\":[");
}

int n48_record_dump(struct n48_record *r, const char *label, uintptr_t address,
                    size_t bytes, void *snapshot) {
    if (!r->active || r->bad || r->dumps >= N48_RECORD_DUMPS_MAX) return 0;
    uint8_t data[N48_RECORD_DUMP_MAX];
    size_t n = bytes < sizeof data ? bytes : sizeof data;
    int readable = n48_vm_read(address, data, n);
    if (snapshot) memcpy(snapshot, data, n);
    append(r, "%s{\"label\":\"%s\",\"address\":\"0x%016" PRIxPTR
        "\",\"requested\":%zu,\"captured\":%zu,\"clipped\":%s,\"state\":\"%s\",\"hex\":\"",
        r->dumps++ ? "," : "", token(label), address, bytes,
        readable ? n : 0, bytes > n ? "true" : "false", readable ? "ok" : "unreadable");
    if (readable) for (size_t i = 0; i < n; ++i) append(r, "%02x", data[i]);
    append(r, "\"}");
    return readable;
}

void n48_record_note(struct n48_record *r, const char *note) {
    /* Called exactly once after all dumps; end closes the remaining object. */
    append(r, "],\"note\":\"%s\"", token(note));
}

static int append_file(const char *line, size_t bytes) {
    int fd = open(N48_RECORD_LOG_PATH, O_WRONLY | O_APPEND | O_CREAT |
                  O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW, 0600);
    if (fd < 0) return errno;
    struct stat st;
    int error = 0, locked = 0;
    if (fstat(fd, &st)) error = errno;
    else if (!S_ISREG(st.st_mode) || st.st_nlink != 1) error = EINVAL;
    else if (flock(fd, LOCK_EX | LOCK_NB)) error = errno;
    else {
        locked = 1;
        if (fstat(fd, &st)) error = errno;
        else if (st.st_size < 0 || st.st_size > N48_RECORD_FILE_MAX ||
                 bytes > N48_RECORD_FILE_MAX - (size_t)st.st_size) error = EFBIG;
        else {
            ssize_t n = write(fd, line, bytes); /* One bounded append; no wait/retry loop. */
            if (n != (ssize_t)bytes) error = n < 0 ? errno : EIO;
        }
    }
    if (locked) flock(fd, LOCK_UN);
    close(fd);
    return error;
}

size_t n48_record_chunk(const struct n48_record *r, size_t part, char *message, size_t capacity) {
    if (!message || !capacity || !r->used || r->used >= sizeof r->line || r->bad) return 0;
    /* Unified logging strips terminal newlines (observed on the VT61 card).
     * Frame only the JSON object; the best-effort JSONL file keeps its newline. */
    if (r->line[r->used - 1] != '\n' || r->used < 2) return 0;
    size_t bytes = r->used - 1;
    size_t parts = (bytes + N48_RECORD_CHUNK_BYTES - 1) / N48_RECORD_CHUNK_BYTES;
    if (part >= parts) return 0;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < bytes; ++i) {
        crc ^= (uint8_t)r->line[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    size_t offset = part * N48_RECORD_CHUNK_BYTES;
    size_t n = bytes - offset;
    if (n > N48_RECORD_CHUNK_BYTES) n = N48_RECORD_CHUNK_BYTES;
    int written = snprintf(message, capacity,
        "N48VA2 pid=%d load=%016" PRIx64 " seq=%" PRIu64
        " part=%zu/%zu offset=%zu bytes=%zu crc32=%08" PRIx32 " %.*s",
        getpid(), load_id, r->seq, part + 1, parts, offset, bytes, ~crc,
        (int)n, r->line + offset);
    return written > 0 && (size_t)written < capacity ? (size_t)written : 0;
}

void n48_record_end(struct n48_record *r, int result, const char *output) {
    if (!r->active) return;
    append(r, ",\"result\":%d,\"output\":\"%s\"}\n", result, token(output));
    if (r->bad) {
        os_log_error(logger, "VT63 record dropped: seq=%{public}llu internal capacity exceeded",
                     (unsigned long long)r->seq);
        return;
    }
    /* Primary transport. Identity on EVERY chunk allows interleaved processes
     * and calls; byte offsets, length and CRC detect missing/truncated payloads.
     * Logging is still best effort: lost entire calls cannot be reconstructed. */
    size_t parts = (r->used - 1 + N48_RECORD_CHUNK_BYTES - 1) / N48_RECORD_CHUNK_BYTES;
    for (size_t part = 0; part < parts; ++part) {
        char message[N48_RECORD_CHUNK_MAX];
        if (n48_record_chunk(r, part, message, sizeof message))
            os_log_error(logger, "%{public}s", message);
    }
    if (atomic_load_explicit(&file_disabled, memory_order_relaxed)) return;
    int error = append_file(r->line, r->used);
    if (error == EPERM || error == EACCES || error == EROFS || error == EFBIG)
        atomic_store_explicit(&file_disabled, 1, memory_order_relaxed);
    if (error && !atomic_exchange_explicit(&file_warning, 1, memory_order_relaxed))
        os_log_error(logger, "VT63 best-effort append failed: seq=%{public}llu errno=%{public}d; use os_log N48VA2 (further file warnings suppressed)",
                     (unsigned long long)r->seq, error);
}
