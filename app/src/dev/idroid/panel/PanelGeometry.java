// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

/** Pure layout and coordinate mapping, shared by drawing and touch routing. */
final class PanelGeometry {
    static final class Bounds {
        final float left, top, right, bottom;
        Bounds(float left, float top, float right, float bottom) {
            this.left = left;
            this.top = top;
            this.right = right;
            this.bottom = bottom;
        }
    }

    static Bounds fit(int width, int height, float aspect, int top, int bottom) {
        if (width <= 0 || height <= 0 || !(aspect > 0) || !Float.isFinite(aspect))
            return new Bounds(0, 0, 0, 0);
        top = Math.max(0, top);
        bottom = Math.max(0, bottom);
        // An unlaid-out or transient window can be smaller than its insets.
        // Leave an empty rectangle until Android supplies valid dimensions.
        if ((long) top + bottom >= height) return new Bounds(0, 0, 0, 0);
        float available = height - top - bottom;
        float w = Math.min(width, available * aspect), h = w / aspect;
        float l = (width - w) / 2, t = top + (available - h) / 2;
        return new Bounds(l, t, l + w, t + h);
    }

    static float normalize(float p, float start, float end) {
        if (!(end > start) || !Float.isFinite(p)) return 0f;
        return Math.max(0f, Math.min(1f, (p - start) / (end - start)));
    }
}
