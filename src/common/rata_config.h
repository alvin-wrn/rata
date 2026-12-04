#ifndef RATA_CONFIG_H
#define RATA_CONFIG_H

#include "common/rata_types.h"

void rata_config_init_defaults(RataViewConfig* cfg);
void rata_config_clamp(RataViewConfig* cfg);
void rata_config_load(RataViewConfig* cfg);
void rata_config_save(const RataViewConfig* cfg);

#endif
