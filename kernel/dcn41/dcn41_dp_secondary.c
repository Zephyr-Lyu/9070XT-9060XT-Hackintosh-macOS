/* roadmap-4k160 852 (H2): see dcn41_dp_secondary.h. The single definition of the flag. */
#include "dcn41_dp_secondary.h"
uint32_t dcn41_dp_no_secondary = 0u;
void dcn41_dp_set_no_secondary(bool none) { dcn41_dp_no_secondary = none ? 1u : 0u; }
uint32_t dcn41_dp_pipe1_secondary = 0u;   /* 859 */
void dcn41_dp_set_pipe1_secondary(bool on) { dcn41_dp_pipe1_secondary = on ? 1u : 0u; }
uint32_t dcn41_dp_boot_htotal_m1 = 0u;
uint32_t dcn41_dp_boot_vtotal_m1 = 0u;
void dcn41_dp_set_boot_timing(uint32_t htotal_m1, uint32_t vtotal_m1) {
 dcn41_dp_boot_htotal_m1 = htotal_m1;
 dcn41_dp_boot_vtotal_m1 = vtotal_m1;
}
