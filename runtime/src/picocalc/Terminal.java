package picocalc;

/** Control of the text console (System.out also supports ANSI escape codes). */
public final class Terminal {
    private Terminal() {}
    public static native void clear();
    public static native void moveTo(int col, int row);
    public static native void setColor(int fg, int bg);
    public static native int cols();
    public static native int rows();
    public static native void cursor(boolean visible);
}
