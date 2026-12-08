#include "common/rata_tables.h"
#include "common/rata_variant.h"

uint32_t rata_table_size(int t) {
    static const uint32_t kSize[RATA_T_COUNT] = { sizeof(RataNode), sizeof(RataWire), sizeof(RataNote), sizeof(RataPortWire),
                                                  sizeof(RataBus), sizeof(RataLayout), sizeof(RataVariant) };
    return kSize[t];
}

int rata_table_cap(int t) {
    static const int kCap[RATA_T_COUNT] = { RATA_MAX_NODES, RATA_MAX_WIRES, RATA_MAX_NOTES, RATA_MAX_PORT_WIRES,
                                            RATA_MAX_BUSES, RATA_MAX_LAYOUTS, RATA_MAX_VARIANTS };
    return kCap[t];
}

static volatile int* top_of(int t) {
    switch (t) {
    case RATA_T_NODES:   return &rata_top.nodes;
    case RATA_T_WIRES:   return &rata_top.wires;
    case RATA_T_NOTES:   return &rata_top.notes;
    case RATA_T_PWIRES:  return &rata_top.pwires;
    case RATA_T_BUSES:   return &rata_top.buses;
    case RATA_T_LAYOUTS: return &rata_top.layouts;
    default:             return &rata_top.variants;
    }
}

int  rata_table_top(int t)             { return *top_of(t); }
void rata_table_raise(int t, int slot) { rata_top_raise(top_of(t), slot); }

void* rata_table_at(const RataAppState* st, int t, int i) {
    switch (t) {
    case RATA_T_NODES:   return (void*)&st->nodes[i];
    case RATA_T_WIRES:   return (void*)&st->wires[i];
    case RATA_T_NOTES:   return (void*)&st->notes[i];
    case RATA_T_PWIRES:  return (void*)&st->pwires[i];
    case RATA_T_BUSES:   return (void*)&st->buses[i];
    case RATA_T_LAYOUTS: return (void*)&st->layouts[i];
    default:             return (void*)&st->variants[i];
    }
}

bool rata_table_kept(const RataAppState* st, int t, int i) {
    switch (t) {
    case RATA_T_NODES:   return st->nodes[i].used || st->nodes[i].parked;
    case RATA_T_WIRES:   return st->wires[i].used || st->wires[i].parked;
    case RATA_T_NOTES:   return st->notes[i].used || st->notes[i].parked;
    case RATA_T_PWIRES:  return st->pwires[i].used;
    case RATA_T_BUSES:   return st->buses[i].used;
    case RATA_T_LAYOUTS: return st->layouts[i].used;
    default:             return st->variants[i].used;
    }
}

void rata_table_clear(RataAppState* st, int t, int i) {
    switch (t) {
    case RATA_T_NODES:   st->nodes[i].used = false; st->nodes[i].parked = false; break;
    case RATA_T_WIRES:   st->wires[i].used = false; st->wires[i].parked = false; st->wires[i].derived = false; break;
    case RATA_T_NOTES:   st->notes[i].used = false; st->notes[i].parked = false; break;
    case RATA_T_PWIRES:  st->pwires[i].used = false; break;
    case RATA_T_BUSES:   st->buses[i].used = false; st->buses[i].registered = false; break;
    case RATA_T_LAYOUTS: st->layouts[i].used = false; break;
    default:             st->variants[i].used = false; break;
    }
}
