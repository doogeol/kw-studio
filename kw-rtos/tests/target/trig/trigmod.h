/* What the test firmware trigmod offers to its module files: a place where their functions report. */
#ifndef TRIGMOD_H
#define TRIGMOD_H

#include <stdint.h>

/* Who reports. */
enum { TRIGMOD_LUT, TRIGMOD_GAIN, TRIGMOD_LEFT, TRIGMOD_LIST, TRIGMOD_OWN, TRIGMOD_WHO };

/* A function of a frame has run. frame: its number. late: that of the context. Any context. */
void trigmod_note(uint32_t who, uint32_t frame, uint32_t late);
/* The frame for which a module has posted its first work. Thread. */
void trigmod_from(uint32_t frame);

#endif /* TRIGMOD_H */
