// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

public final class PanelGeometryTest {
    private static void check(boolean yes, String message) {
        if (!yes) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        float aspect = 1170f / 2532f;
        int[][] windows = {{1080, 2316, 106, 113}, {1440, 3088, 120, 144},
                           {720, 1280, 0, 0}, {400, 900, 0, 90}};
        for (int[] w : windows) {
            PanelGeometry.Bounds b = PanelGeometry.fit(w[0], w[1], aspect, w[2], w[3]);
            check(b.top >= w[2] - .01f && b.bottom <= w[1] - w[3] + .01f, "safe vertical bounds");
            check(Math.abs((b.right-b.left)/(b.bottom-b.top)-aspect)<.00001f, "aspect");
            check(PanelGeometry.normalize(b.top, b.top, b.bottom)==0f, "top");
            check(PanelGeometry.normalize(b.bottom, b.top, b.bottom)==1f, "bottom");
            check(PanelGeometry.normalize(b.bottom+8, b.top, b.bottom)==1f, "outside bottom");
            check(Math.abs(PanelGeometry.normalize((b.top+b.bottom)/2,b.top,b.bottom)-.5f)<.00001f,"center");
            check(b.left >= -.01f && b.right <= w[0]+.01f, "horizontal bounds");
        }
        PanelGeometry.Bounds empty = PanelGeometry.fit(1080, 100, aspect, 100, 100);
        check(empty.bottom==empty.top, "invalid dimensions");
        check(Float.isFinite(PanelGeometry.normalize(0,0,0)), "no NaN");
        System.out.println("Panel geometry: four viewport shapes and invalid dimensions passed");
    }
}
