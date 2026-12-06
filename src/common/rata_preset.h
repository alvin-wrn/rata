#ifndef RATA_PRESET_H
#define RATA_PRESET_H

/* Presets: a group of nodes saved with their settings, the wires between them, their relative
   positions and their notes. One file per preset in %APPDATA%\RATA\Presets\<name>.rpreset.
   Device nodes keep their device id and name; when a preset is used on a setup without that
   device, the node stays on the map marked as missing so it can be replaced. */

#include "rata_types.h"

#define RATA_MAX_PRESETS 64

typedef struct RataPresetInfo {
    wchar_t path[260];
    char    name[96];        /* UTF-8, the file name without extension */
    int     n_nodes;
    int     n_notes;
    uint8_t media;           /* bit 0: audio nodes, bit 1: video nodes */
} RataPresetInfo;

typedef struct RataPreset {
    int      n_nodes;                              /* nodes[0 .. n_nodes) (unused slots possible) */
    RataNode nodes[RATA_MAX_NODES];                /* x / y relative to the group's top-left corner */
    char     ref_name[RATA_MAX_NODES][48];         /* Bus / Layout nodes: the bus or layout name */
    bool     ref_mono[RATA_MAX_NODES];             /* Bus nodes: mono routing */
    char     dev_name[RATA_MAX_NODES][RATA_MAX_STR]; /* Device nodes: the device name when saved */
    int      n_wires;
    RataWire wires[RATA_MAX_WIRES];                /* node indices into nodes[] */
    int      n_notes;
    RataNote notes[RATA_MAX_NOTES];                /* node indices into nodes[]; map notes relative */
    /* Variants come whole (every position): nodes carry variant = index + 1 into variants[];
       parked nodes / wires belong to positions that are not the active one */
    RataVariant  variants[RATA_MAX_VARIANTS];      /* box relative like the nodes */
    RataPortWire pwires[RATA_MAX_PORT_WIRES];      /* node indices into nodes[], variant into variants[] */
} RataPreset;

void  rata_preset_dir(wchar_t* out, size_t cap);                         /* created when missing */
bool  rata_preset_path_for(const char* name, wchar_t* out, size_t cap);  /* false: not a valid file name */

/* Selected nodes (all their wires between them, their node / param notes) and selected map notes.
   A selected node inside a variant brings the whole variant. */
bool  rata_preset_save(const RataAppState* st, const bool* sel_nodes, const bool* sel_notes, const wchar_t* path);

/* Heap copy (free() it), NULL when the file cannot be read or is not a preset */
RataPreset* rata_preset_load(const wchar_t* path);

/* The preset list (sorted by name), read again by rata_preset_refresh */
void  rata_preset_refresh(void);
const RataPresetInfo* rata_preset_list(int* out_n);

#endif
