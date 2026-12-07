#ifndef RATA_CONFIG_H
#define RATA_CONFIG_H

#include "common/rata_types.h"

void rata_config_init_defaults(RataViewConfig* cfg);
void rata_config_clamp(RataViewConfig* cfg);
void rata_state_init_defaults(RataAppState* st);
void rata_config_load(RataAppState* st);

/* What the last load found, for the window to tell */
typedef enum RataConfigNotice {
    RATA_CFG_OK = 0,
    RATA_CFG_FROM_BACKUP,   /* rata.ini was damaged: its backup was loaded */
    RATA_CFG_DAMAGED,       /* damaged and no backup: what could be read of it */
    RATA_CFG_NEWER          /* written by a newer RATA: a copy was kept */
} RataConfigNotice;
RataConfigNotice rata_config_load_notice(void);

/* Marks the state as changed; cheap, call it after every edit. rata_config_flush writes it. */
void rata_config_save(const RataAppState* st);

/* Writes a marked state once the edits pause (UI timer), or right now (closing). False while
   the file can't be written; it keeps trying. */
bool rata_config_flush(const RataAppState* st, bool at_once);

/* The same file at another path: a project. Opening fills st from defaults; false leaves it
   in an undefined state, so open into a spare one. */
bool rata_config_save_as(const RataAppState* st, const wchar_t* path);
bool rata_config_open(RataAppState* st, const wchar_t* path);

#endif
