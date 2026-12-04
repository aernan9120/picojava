import picocalc.*;

/**
 * Bouncing balls. Each frame erases a ball at its old position and draws it
 * at the new one, so no off-screen buffer is needed. Press any key to quit.
 * (picocalc.Canvas gives flicker-free full-frame drawing, but a full
 * 320x320 canvas needs 200 KB of heap.)
 */
public class Graphics {
    public static void main(String[] args) throws Exception {
        Display.clear(Display.NAVY);
        int n = 12, r = 10;
        int[] x = new int[n], y = new int[n], vx = new int[n], vy = new int[n], col = new int[n];
        java.util.Random rnd = new java.util.Random();
        for (int i = 0; i < n; i++) {
            x[i] = rnd.nextInt(280) + 20; y[i] = rnd.nextInt(260) + 40;
            vx[i] = rnd.nextInt(7) - 3; vy[i] = rnd.nextInt(7) - 3;
            if (vx[i] == 0) vx[i] = 2;
            col[i] = Display.rgb(rnd.nextInt(200) + 55, rnd.nextInt(200) + 55, rnd.nextInt(200) + 55);
        }
        long frames = 0, t0 = System.currentTimeMillis();
        while (Keyboard.poll() < 0) {
            for (int i = 0; i < n; i++) {
                Display.fillCircle(x[i], y[i], r, Display.NAVY);
                x[i] += vx[i]; y[i] += vy[i];
                if (x[i] < r || x[i] > 319 - r) { vx[i] = -vx[i]; x[i] += 2 * vx[i]; }
                if (y[i] < 20 + r || y[i] > 319 - r) { vy[i] = -vy[i]; y[i] += 2 * vy[i]; }
                Display.fillCircle(x[i], y[i], r, col[i]);
            }
            frames++;
            long dt = System.currentTimeMillis() - t0;
            if (dt > 0) Display.drawText(4, 4, "FPS " + (frames * 1000 / dt) + "  heap free " + Runtime.getRuntime().freeMemory() / 1024 + "K  ", Display.WHITE, Display.BLACK);
        }
        Terminal.clear();
    }
}
