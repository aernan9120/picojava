package picocalc;

/**
 * Raw keyboard access. Events are ints: low 8 bits = key code,
 * RELEASE bit set for key-up events, plus modifier bits.
 */
public final class Keyboard {
    private Keyboard() {}

    public static final int UP = 0xB5, DOWN = 0xB6, LEFT = 0xB4, RIGHT = 0xB7;
    public static final int ESC = 0xB1, BACKSPACE = 0x08, TAB = 0x09, ENTER = 0x0A;
    public static final int DEL = 0xD4, INSERT = 0xD1, HOME = 0xD2, END = 0xD5, PAGE_UP = 0xD6, PAGE_DOWN = 0xD7;
    public static final int BREAK = 0xD0, CAPS_LOCK = 0xC1;
    public static final int F1 = 0x81, F2 = 0x82, F3 = 0x83, F4 = 0x84, F5 = 0x85, F6 = 0x86, F7 = 0x87, F8 = 0x88, F9 = 0x89, F10 = 0x90;
    public static final int ALT = 0xA1, SHIFT_L = 0xA2, SHIFT_R = 0xA3, SYM = 0xA4, CTRL = 0xA5, POWER = 0x91;

    public static final int RELEASE = 0x100, MOD_CTRL = 0x200, MOD_SHIFT = 0x400, MOD_ALT = 0x800;

    /** Next key event or -1 if none (non-blocking). */
    public static native int poll();
    /** Wait for the next key press; returns the event (code | modifiers). */
    public static native int read();
    public static native boolean available();
    /** Whether a key is currently held down. */
    public static native boolean isDown(int code);

    public static int code(int event) { return event & 0xFF; }
    public static boolean isRelease(int event) { return (event & RELEASE) != 0; }
    /** Wait for a key press and return just its code. */
    public static int readKey() { return code(read()); }
}
