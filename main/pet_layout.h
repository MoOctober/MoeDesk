#pragma once

/* Shared 400x300 grid: one hairline frame, 12 px padding, illustration on
 * the left and a right-hand text column. The illustration slot is 130 px
 * wide; if ART_YOSHINO_W changes, keep COL_X = PAD + ART_YOSHINO_W + 14. */

#define FRAME_X     2
#define FRAME_Y     2
#define FRAME_W     396
#define FRAME_H     296

#define PAD         12
#define ART_X       PAD
#define ART_Y       14

#define COL_X       156
#define COL_R       388

#define CLOCK_X     COL_X
#define CLOCK_Y     42
#define CLOCK_SCALE 7
#define CLOCK_ADV   (6 * CLOCK_SCALE)   /* 42 px per digit cell */
#define CLOCK_GAP   14                  /* colon column */

#define STATUS_Y    13

// A-F use three small replaceable portraits. G is a portrait-free clock.
#define PET_HOME_COVER 6
#define PET_HOME_LAYOUTS 7
_Static_assert(PET_HOME_LAYOUTS<=8,"NVS layout94 has three layout bits");
static inline unsigned pet_home_art_slot(unsigned layout){return layout<PET_HOME_COVER?layout%3:3;}
