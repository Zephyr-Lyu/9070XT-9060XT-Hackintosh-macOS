#ifndef N48_DCN41_PAIR_H
#define N48_DCN41_PAIR_H
#include "dcn41.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Low-level pair IO, not a mode switch. No current production caller.
 * Caller must hold primary owner lock and pin old/new allocations. Qualification
 * means live ODM0 routes OPP0+3, HUBP0/3 use OTG0 and its update lock covers both.
 * The API does not establish that routing; do not pass true before it is proven.
 * Failure after lock attempt retains lock/pins. No recovery or clock writes. */
struct dcn41_pair_result { uint32_t stage; bool mutation_possible; };
int dcn41_pair03_flip(struct dcn41_dev *, uint64_t mc, bool group_qualified,
                     struct dcn41_pair_result *);
struct dcn41_pair_sample {
    bool valid, pending[2];
    uint64_t current[2], earliest[2];
    uint32_t frame;
};
/* Bounded repeat-read snapshot, not hardware-atomic. No reads on marked gated pipes. */
int dcn41_pair03_sample(struct dcn41_dev *, struct dcn41_pair_sample *);
#ifdef __cplusplus
}
#endif
#endif
