#ifndef RATA_CONFIG_H
#define RATA_CONFIG_H

#include "common/rata_types.h"

void rata_config_init_defaults(RataViewConfig* cfg);
void rata_config_clamp(RataViewConfig* cfg);
void rata_state_init_defaults(RataAppState* st);
void rata_config_load(RataAppState* st);
void rata_config_save(const RataAppState* st);

#endif
