#pragma once
#include <stddef.h>
#include <stdint.h>

/* Internal recorder API, never exported from the bundle. The constructor
 * latches the switch once. There is deliberately no runtime enable/reset API. */
#define N48_RECORD_DUMP_MAX 512u
#define N48_RECORD_DUMPS_MAX 4u
#define N48_RECORD_LINE_MAX 8192u
#define N48_RECORD_FILE_MAX (4u * 1024u * 1024u)
#define N48_RECORD_CHUNK_BYTES 512u
#define N48_RECORD_CHUNK_MAX 704u
enum n48_record_mode { N48_RECORD_OFF, N48_RECORD_CAPTURE, N48_RECORD_CREATE, N48_RECORD_DECODE };
struct n48_record {
    char line[N48_RECORD_LINE_MAX];
    size_t used;
    uint64_t seq;
    unsigned dumps;
    int active, bad;
};
enum n48_record_mode n48_record_mode(void);
int n48_vm_read(uintptr_t address, void *copy, size_t bytes);
int n48_vm_write(uintptr_t address, const void *copy, size_t bytes);
void n48_record_begin(struct n48_record *, const char *call, const uintptr_t *args, unsigned count);
/* snapshot is optional, trusted local storage of at least min(bytes, MAX).
 * The only externally supplied addresses are copied through Mach APIs. */
int n48_record_dump(struct n48_record *, const char *label, uintptr_t address,
                    size_t bytes, void *snapshot);
void n48_record_note(struct n48_record *, const char *note);
void n48_record_end(struct n48_record *, int result, const char *output);
/* Same bounded formatter used by os_log and the host transport tests. part is
 * zero based. Returns zero on invalid input, otherwise the message length. */
size_t n48_record_chunk(const struct n48_record *, size_t part, char *, size_t);

#ifdef N48_RECORD_TEST_PATHS
#define N48_RECORD_SWITCH_PATH ".tmp/record-test/switch"
#define N48_RECORD_LOG_PATH ".tmp/record-test/record.log"
#else
#define N48_RECORD_SWITCH_PATH "/private/tmp/n48va-record"
#define N48_RECORD_LOG_PATH "/private/tmp/n48va-record.log"
#endif
