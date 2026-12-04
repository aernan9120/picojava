import picocalc.*;
import java.util.*;

/** Classic snake. Arrow keys steer, ESC quits. Packaged as Snake.jar.
 *  Draws incrementally (only changed cells), so it needs very little memory. */
public class Snake {
    static final int CELL = 10, W = 32, H = 30, TOP = 20;

    record Point(int x, int y) {}

    static void cell(Point p, int color) {
        Display.fillRect(p.x() * CELL, TOP + p.y() * CELL, CELL - 1, CELL - 1, color);
    }

    public static void main(String[] args) throws Exception {
        Random rnd = new Random();
        Display.clear(Display.BLACK);
        Display.fillRect(0, 0, 320, TOP - 2, Display.DARK_GRAY);
        Deque<Point> body = new ArrayDeque<>();
        body.add(new Point(10, 10));
        int dx = 1, dy = 0, score = 0;
        Point food = new Point(20, 15);
        long tick = 120;
        boolean alive = true;
        while (alive) {
            long t0 = System.currentTimeMillis();
            int ev;
            while ((ev = Keyboard.poll()) >= 0) {
                if (Keyboard.isRelease(ev)) continue;
                switch (Keyboard.code(ev)) {
                    case Keyboard.UP: if (dy == 0) { dx = 0; dy = -1; } break;
                    case Keyboard.DOWN: if (dy == 0) { dx = 0; dy = 1; } break;
                    case Keyboard.LEFT: if (dx == 0) { dx = -1; dy = 0; } break;
                    case Keyboard.RIGHT: if (dx == 0) { dx = 1; dy = 0; } break;
                    case Keyboard.ESC: alive = false; break;
                }
            }
            Point head = body.peekFirst();
            Point next = new Point((head.x() + dx + W) % W, (head.y() + dy + H) % H);
            if (body.contains(next)) break;
            body.addFirst(next);
            cell(next, Display.GREEN);
            if (next.equals(food)) {
                score += 10;
                Sound.tone(880, 40);
                if (tick > 50) tick -= 5;
                do food = new Point(rnd.nextInt(W), rnd.nextInt(H)); while (body.contains(food));
            } else cell(body.removeLast(), Display.BLACK);
            cell(food, Display.RED);
            Display.drawText(4, 3, "SNAKE  score " + score + "  ", Display.WHITE, Display.DARK_GRAY);
            long dt = System.currentTimeMillis() - t0;
            if (dt < tick) Thread.sleep(tick - dt);
        }
        Sound.tone(220, 300);
        Display.drawText(100, 150, " GAME OVER ", Display.WHITE, Display.RED, Display.FONT_LARGE);
        Thread.sleep(1500);
        Terminal.clear();
        System.out.println("Final score: " + score);
    }
}
