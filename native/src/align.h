#ifndef YD_ALIGN_H
#define YD_ALIGN_H

#include <climits>

namespace ydalign {

struct Rect {
    int left;
    int top;
    int right;
    int bottom;
};

struct Result {
    int dx;
    int dy;
    int guide_v;
    int guide_h;
};

/* Compute snap offsets aligning the moving rect's edges/center to any target
 * rect's edges/center. guide_v / guide_h are the aligned target lines (same
 * coordinate space as the input rects), or INT_MIN when not snapped. */
inline Result compute(const Rect& moving, const Rect* targets, int count, int threshold) {
    Result res = {0, 0, INT_MIN, INT_MIN};
    const int mx[3] = {moving.left, (moving.left + moving.right) / 2, moving.right};
    const int my[3] = {moving.top, (moving.top + moving.bottom) / 2, moving.bottom};
    int best_dx = threshold + 1;
    int best_dy = threshold + 1;
    int best_gx = INT_MIN;
    int best_gy = INT_MIN;
    for (int i = 0; i < count; ++i) {
        const Rect& t = targets[i];
        const int tx[3] = {t.left, (t.left + t.right) / 2, t.right};
        const int ty[3] = {t.top, (t.top + t.bottom) / 2, t.bottom};
        for (int a = 0; a < 3; ++a) {
            for (int b = 0; b < 3; ++b) {
                int d = tx[b] - mx[a];
                int ad = d < 0 ? -d : d;
                if (ad <= threshold && ad < best_dx) {
                    best_dx = ad;
                    res.dx = d;
                    best_gx = tx[b];
                }
                d = ty[b] - my[a];
                ad = d < 0 ? -d : d;
                if (ad <= threshold && ad < best_dy) {
                    best_dy = ad;
                    res.dy = d;
                    best_gy = ty[b];
                }
            }
        }
    }
    if (best_dx <= threshold) {
        res.guide_v = best_gx;
    } else {
        res.dx = 0;
    }
    if (best_dy <= threshold) {
        res.guide_h = best_gy;
    } else {
        res.dy = 0;
    }
    return res;
}

}  // namespace ydalign

#endif  // YD_ALIGN_H
