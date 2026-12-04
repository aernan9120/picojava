package picocalc;

/**
 * Direct access to the PicoCalc's 320x320 LCD. Colours are RGB565.
 * Drawing with Display switches the screen out of text-console scrolling.
 */
public final class Display {
    private Display() {}

    public static final int BLACK = 0x0000, WHITE = 0xFFFF, RED = 0xF800, GREEN = 0x07E0, BLUE = 0x001F,
        YELLOW = 0xFFE0, CYAN = 0x07FF, MAGENTA = 0xF81F, GRAY = 0x8410, DARK_GRAY = 0x4208,
        LIGHT_GRAY = 0xC618, ORANGE = 0xFD20, BROWN = 0xA145, PINK = 0xFE19, NAVY = 0x000F, DARK_GREEN = 0x03E0;
    /** Font ids for drawText */
    public static final int FONT_SMALL = 0, FONT_LARGE = 1;
    /** Pass as background for transparent text */
    public static final int TRANSPARENT = -1;

    public static native int width();
    public static native int height();
    public static native void fillRect(int x, int y, int w, int h, int color);
    public static native void drawPixel(int x, int y, int color);
    /** Copy RGB565 pixels (row-major, 'stride' pixels per row) to the screen. */
    public static native void blit(int x, int y, int w, int h, short[] pixels, int offset, int stride);
    public static native void drawText(int x, int y, String s, int fg, int bg, int font);
    public static native int fontWidth(int font);
    public static native int fontHeight(int font);
    /** LCD backlight 0..255 (if supported by the keyboard controller firmware). */
    public static native void backlight(int level);

    public static int rgb(int r, int g, int b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xF8) >> 3); }
    public static void clear(int color) { fillRect(0, 0, width(), height(), color); }
    public static void clear() { clear(BLACK); }
    public static void drawText(int x, int y, String s, int fg) { drawText(x, y, s, fg, TRANSPARENT, FONT_SMALL); }
    public static void drawText(int x, int y, String s, int fg, int bg) { drawText(x, y, s, fg, bg, FONT_SMALL); }
    public static void blit(int x, int y, int w, int h, short[] pixels) { blit(x, y, w, h, pixels, 0, w); }
    public static int textWidth(String s, int font) { return s.length() * fontWidth(font); }

    public static void hline(int x, int y, int w, int c) { fillRect(x, y, w, 1, c); }
    public static void vline(int x, int y, int h, int c) { fillRect(x, y, 1, h, c); }
    public static void drawRect(int x, int y, int w, int h, int c) {
        hline(x, y, w, c);
        hline(x, y + h - 1, w, c);
        vline(x, y, h, c);
        vline(x + w - 1, y, h, c);
    }
    public static void drawLine(int x0, int y0, int x1, int y1, int c) {
        if (y0 == y1) { if (x1 < x0) { int t = x0; x0 = x1; x1 = t; } hline(x0, y0, x1 - x0 + 1, c); return; }
        if (x0 == x1) { if (y1 < y0) { int t = y0; y0 = y1; y1 = t; } vline(x0, y0, y1 - y0 + 1, c); return; }
        int dx = Math.abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int dy = -Math.abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            drawPixel(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
    public static void drawCircle(int cx, int cy, int r, int c) {
        int x = r, y = 0, err = 1 - r;
        while (x >= y) {
            drawPixel(cx + x, cy + y, c); drawPixel(cx + y, cy + x, c);
            drawPixel(cx - y, cy + x, c); drawPixel(cx - x, cy + y, c);
            drawPixel(cx - x, cy - y, c); drawPixel(cx - y, cy - x, c);
            drawPixel(cx + y, cy - x, c); drawPixel(cx + x, cy - y, c);
            y++;
            if (err < 0) err += 2 * y + 1;
            else { x--; err += 2 * (y - x) + 1; }
        }
    }
    public static void fillCircle(int cx, int cy, int r, int c) {
        int x = r, y = 0, err = 1 - r;
        while (x >= y) {
            hline(cx - x, cy + y, 2 * x + 1, c);
            hline(cx - x, cy - y, 2 * x + 1, c);
            hline(cx - y, cy + x, 2 * y + 1, c);
            hline(cx - y, cy - x, 2 * y + 1, c);
            y++;
            if (err < 0) err += 2 * y + 1;
            else { x--; err += 2 * (y - x) + 1; }
        }
    }
    public static void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, int c) {
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
        if (y1 > y2) { int t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
        for (int y = y0; y <= y2; y++) {
            int xa = edge(x0, y0, x2, y2, y);
            int xb = y < y1 ? edge(x0, y0, x1, y1, y) : edge(x1, y1, x2, y2, y);
            if (xa > xb) { int t = xa; xa = xb; xb = t; }
            hline(xa, y, xb - xa + 1, c);
        }
    }
    private static int edge(int xa, int ya, int xb, int yb, int y) {
        if (yb == ya) return xa;
        return xa + (xb - xa) * (y - ya) / (yb - ya);
    }
}
