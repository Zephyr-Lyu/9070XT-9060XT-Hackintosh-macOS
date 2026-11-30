#ifndef DCN41_DP_LINK_H
#define DCN41_DP_LINK_H
#include "dcn41_aux1.h"
#include "dcn41_dp_training.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Concrete bridge: training DPCD reads/writes go through the AUX1 register
 * engine. Source callbacks remain REQUIRED; AUX success cannot stand in for
 * acknowledged PHY programming. No runtime owner registers this bridge yet. */
struct dcn41_dp_link {
 struct dcn41_aux1_io aux_io;
 struct dcn41_aux1_state aux;
 struct dcn41_dp_training_state training;
 void *source_ctx;
 bool (*pattern)(void *,unsigned);
 bool (*lanes)(void *,uint8_t,uint8_t);
 bool (*wait)(void *,uint32_t);
 bool (*healthy)(void *);
};
enum dcn41_dp_training_error dcn41_dp_link_train(struct dcn41_dp_link *,
 const struct dcn41_dp_training_config *);
#ifdef __cplusplus
}
#endif
#endif
