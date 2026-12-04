package picocalc;

/**
 * An off-screen RGB565 image (in PSRAM when available). Draw into it and
 * then {@link #show} it to update the screen without flicker.
 */
public final class Canvas {
    public final int width, height;
    public final short[] pixels;

    public Canvas(int width, int height) {
        this.width = width;
        this.height = height;
        this.pixels = new short[width * height];
    }
    public static Canvas screen() { return new Canvas(Display.width(), Display.height()); }

    public void clear(int c) { java.util.Arrays.fill(pixels, (short) c); }
    public void setPixel(int x, int y, int c) {
        if (x >= 0 && y >= 0 && x < width && y < height) pixels[y * width + x] = (short) c;
    }
    public int getPixel(int x, int y) { return pixels[y * width + x] & 0xFFFF; }
    public void fillRect(int x, int y, int w, int h, int c) {
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > width) w = width - x;
        if (y + h > height) h = height - y;
        if (w <= 0 || h <= 0) return;
        short s = (short) c;
        for (int j = 0; j < h; j++) {
            int o = (y + j) * width + x;
            for (int i = 0; i < w; i++) pixels[o + i] = s;
        }
    }
    public void drawRect(int x, int y, int w, int h, int c) {
        fillRect(x, y, w, 1, c);
        fillRect(x, y + h - 1, w, 1, c);
        fillRect(x, y, 1, h, c);
        fillRect(x + w - 1, y, 1, h, c);
    }
    public void drawLine(int x0, int y0, int x1, int y1, int c) {
        int dx = Math.abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int dy = -Math.abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            setPixel(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
    public void fillCircle(int cx, int cy, int r, int c) {
        for (int y = -r; y <= r; y++) {
            int w = (int) Math.sqrt(r * r - y * y);
            fillRect(cx - w, cy + y, 2 * w + 1, 1, c);
        }
    }
    public void drawCircle(int cx, int cy, int r, int c) {
        int x = r, y = 0, err = 1 - r;
        while (x >= y) {
            setPixel(cx + x, cy + y, c); setPixel(cx + y, cy + x, c);
            setPixel(cx - y, cy + x, c); setPixel(cx - x, cy + y, c);
            setPixel(cx - x, cy - y, c); setPixel(cx - y, cy - x, c);
            setPixel(cx + y, cy - x, c); setPixel(cx + x, cy - y, c);
            y++;
            if (err < 0) err += 2 * y + 1;
            else { x--; err += 2 * (y - x) + 1; }
        }
    }
    /** Draw another canvas (sprite) into this one; pixels equal to 'transparent' are skipped (-1 = none). */
    public void drawImage(Canvas img, int x, int y, int transparent) {
        for (int j = 0; j < img.height; j++) {
            int ty = y + j;
            if (ty < 0 || ty >= height) continue;
            for (int i = 0; i < img.width; i++) {
                int tx = x + i;
                if (tx < 0 || tx >= width) continue;
                short p = img.pixels[j * img.width + i];
                if (transparent >= 0 && (p & 0xFFFF) == transparent) continue;
                pixels[ty * width + tx] = p;
            }
        }
    }
    public void show() { Display.blit(0, 0, width, height, pixels, 0, width); }
    public void show(int x, int y) { Display.blit(x, y, width, height, pixels, 0, width); }
    /** Copy just a region of the canvas to the same region of the screen. */
    public void showRegion(int x, int y, int w, int h) {
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > width) w = width - x;
        if (y + h > height) h = height - y;
        if (w > 0 && h > 0) Display.blit(x, y, w, h, pixels, y * width + x, width);
    }
}
