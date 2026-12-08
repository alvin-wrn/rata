#ifndef RATA_PRESET_H
#define RATA_PRESET_H

/* Presets: a group of nodes saved with their settings, the wires between them, their relative
   positions and their notes. One file per preset in %APPDATA%\RATA\Presets\<name>.rpreset.
   Device nodes keep their device id and name; when a preset is used on a setup without that
   device, the node stays on the map marked as missing so it can be replaced.

   The presets RATA comes with are files like any other. They are in the Presets folder beside
   rata.exe and are copied once to the user's folder, where they can be changed, renamed or
   deleted: what was already copied is never copied again. Their device nodes name what the
   device is for (RATA_ROLE_*) and take this machine's when they are used.

   Lines before the first node: category (none: the user's own), tags (more words the search
   finds) and new_layouts (its layouts never join one on the map with the same name). */

#include "rata_types.h"

#define RATA_MAX_PRESETS 2048

/* Device ids that stand for a kind of device */
#define RATA_ROLE_MIC    L"ROLE:MIC"     /* default audio input */
#define RATA_ROLE_INST   L"ROLE:INST"    /* instrument: the default input, or another one beside a mic */
#define RATA_ROLE_OUT    L"ROLE:OUT"     /* default audio output */
#define RATA_ROLE_SCREEN L"MON:ROLE"     /* primary monitor */
#define RATA_ROLE_CAMERA L"CAM:ROLE"     /* first camera */
#define RATA_ROLE_CAM2   L"CAM:ROLE2"    /* second camera */

/* Categories of the library and the Add menu, audio first */
typedef enum RataPresetCat {
    RATA_PCAT_VOICE = 0,
    RATA_PCAT_GUITAR_CLEAN,
    RATA_PCAT_GUITAR_GAIN,
    RATA_PCAT_BASS,
    RATA_PCAT_STUDIO,
    RATA_PCAT_RECORD,
    RATA_PCAT_LOOKS,
    RATA_PCAT_STREAM,
    RATA_PCAT_PRODUCTION,
    RATA_PCAT_COUNT
} RataPresetCat;
const char* rata_preset_cat_name(int cat);       /* "Voice", "Bass", ... */
bool        rata_preset_cat_is_video(int cat);

typedef struct RataPresetInfo {
    wchar_t path[260];
    char    name[96];        /* UTF-8, the file name without extension */
    int     n_nodes;
    int     n_notes;
    uint8_t media;           /* bit 0: audio nodes, bit 1: video nodes */
    int8_t  cat;             /* RataPresetCat, -1 none */
    char    tags[112];       /* lower case, may be empty */
} RataPresetInfo;

typedef struct RataPreset {
    bool     new_layouts;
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
   A selected node inside a variant brings the whole variant. A file that is overwritten keeps its
   category and tags. */
bool  rata_preset_save(const RataAppState* st, const bool* sel_nodes, const bool* sel_notes, const wchar_t* path);

/* Heap copy (free() it), NULL when the file cannot be read or is not a preset */
RataPreset* rata_preset_load(const wchar_t* path);
/* The number rata_preset_save gives each node of st (-1: left out) and the variants that come
   whole (RATA_MAX_VARIANTS entries). Returns how many nodes. */
int   rata_preset_numbers(const RataAppState* st, const bool* sel_nodes, int* num, bool* var_in);
bool  rata_preset_set_category(const wchar_t* path, int cat);            /* -1: none */

/* Copies the presets that come with RATA and were never copied before */
void  rata_preset_install(void);

/* The preset list (sorted by name), read again by rata_preset_refresh */
void  rata_preset_refresh(void);
const RataPresetInfo* rata_preset_list(int* out_n);

#endif
