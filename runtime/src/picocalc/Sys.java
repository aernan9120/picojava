package picocalc;

/** Miscellaneous system functions. */
public final class Sys {
    private Sys() {}
    /** Battery charge in percent, or -1 if unknown. */
    public static native int battery();
    /** Size of the detected PSRAM in bytes (0 if none). */
    public static native int psramSize();
    public static native void reboot();
    public static native void kbdBacklight(int level);
    public static native long uptimeMillis();
    public static native int gcCount();
    public static native String platform();
}
