#ifndef RATA_TEXT_H
#define RATA_TEXT_H

/* Texts kept once for the whole program: an id stands for the text, the same text always has
   the same id, and what an id gives back never moves or changes. So a structure that is copied
   a lot (a node, an undo step) can hold a path or a name in four bytes. 0 is the empty text.
   Any thread. */

#include <stdint.h>
#include <wchar.h>

uint32_t       rata_text(const char* s);
const char*    rata_text_get(uint32_t id);
uint32_t       rata_text_w(const wchar_t* s);
const wchar_t* rata_text_w_get(uint32_t id);

#endif
