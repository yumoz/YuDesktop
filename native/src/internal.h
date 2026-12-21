#ifndef YD_INTERNAL_H
#define YD_INTERNAL_H

/* Internal cross-module hooks between grid_window.cpp and note_window.cpp.
 * Rect arrays are 4 ints per rect: left, top, right, bottom (screen coords). */

/* Update cached note rectangles used for grid drag alignment. */
void yd_grid_snap_set_note_rects(const int* flat_screen_rects, int count);

/* Copy current grid display rectangles (screen coords) for note drag alignment.
 * Returns the number of rects written (capped at capacity). */
int yd_grid_snap_get_grid_rects(int* flat_screen_rects, int capacity);

/* Draw alignment guide lines in the desktop overlay; pass INT_MIN to hide one. */
void yd_grid_snap_show_guides(int guide_v_screen, int guide_h_screen);

#endif  // YD_INTERNAL_H
