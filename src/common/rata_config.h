#ifndef RATA_CONFIG_H
#define RATA_CONFIG_H

#include "common/rata_types.h"

void rata_config_init_defaults(RataViewConfig* cfg);
void rata_config_clamp(RataViewConfig* cfg);
void rata_state_init_defaults(RataAppState* st);
void rata_config_load(RataAppState* st);

/* Several RATAs open at once. The first keeps rata.ini, the second rata-2.ini... Set before loading, 1 = the first */
void rata_config_set_instance(int n);
int  rata_config_instance(void);
/* May there be several? Off until the user turns it on; for all of them, so it has a file of its own */
bool rata_config_several(void);
bool rata_config_set_several(bool on);

/* What the last load found, for the window to tell */
typedef enum RataConfigNotice {
    RATA_CFG_OK = 0,
    RATA_CFG_FROM_BACKUP,   /* rata.ini was damaged: its backup was loaded */
    RATA_CFG_DAMAGED,       /* damaged and no backup: what could be read of it */
    RATA_CFG_NEWER          /* written by a newer RATA: a copy was kept */
} RataConfigNotice;
RataConfigNotice rata_config_load_notice(void);

/* A node that came from another computer: nothing in it may be out of what the program expects */
void rata_config_clean_node(RataNode* nd);

/* Marks the state as changed; cheap, call it after every edit. rata_config_flush writes it. */
void rata_config_save(const RataAppState* st);

/* Writes a marked state once the edits pause (UI timer), or right now (closing). False while
   the file can't be written; it keeps trying. */
bool rata_config_flush(const RataAppState* st, bool at_once);

/* While the map of someone else is being worked on nothing is written: the file keeps the own one */
void rata_config_hold(bool on);
/* Another number after every rata_config_save */
uint32_t rata_config_edits(void);

/* The same file at another path: a project. Opening fills st from defaults; false leaves it
   in an undefined state, so open into a spare one. */
bool rata_config_save_as(const RataAppState* st, const wchar_t* path);
bool rata_config_open(RataAppState* st, const wchar_t* path);

#endif
