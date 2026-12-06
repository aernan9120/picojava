package picocalc;

/**
 * The PicoCalc's 8 MB PSRAM chip as bulk storage. It is not part of the Java
 * heap: data is copied in and out by byte address (0 .. size()-1), at a few
 * MB/s. Use it for big data that does not fit in the heap (maps, images,
 * sound, tables) and copy the part you need into an array.
 *
 * short[] and int[] are stored as little-endian bytes, so an int written at
 * address a occupies a..a+3 and can be read back with readInt(a).
 */
public final class PSRAM {
    private PSRAM() {}

    /** Size in bytes, or 0 if no PSRAM was found. */
    public static native int size();

    /** How the chip was detected (for troubleshooting). */
    public static native String info();

    /** true if the PSRAM chip was found. */
    public static boolean available() { return size() > 0; }

    private static native void copy(int addr, Object array, int byteOff, int byteLen, boolean write);

    private static void check(int addr, int arrayLen, int off, int len, int elemSize) {
        if (off < 0 || len < 0 || off > arrayLen - len)
            throw new ArrayIndexOutOfBoundsException("off=" + off + " len=" + len + " array length=" + arrayLen);
        int size = size();
        if (size == 0) throw new IllegalStateException("no PSRAM found");
        if (addr < 0 || (long) addr + (long) len * elemSize > size)
            throw new IndexOutOfBoundsException("PSRAM address " + addr + " + " + ((long) len * elemSize) + " bytes > " + size);
    }

    public static void read(int addr, byte[] dst, int off, int len) {
        check(addr, dst.length, off, len, 1);
        copy(addr, dst, off, len, false);
    }
    public static void write(int addr, byte[] src, int off, int len) {
        check(addr, src.length, off, len, 1);
        copy(addr, src, off, len, true);
    }
    public static void read(int addr, byte[] dst) { read(addr, dst, 0, dst.length); }
    public static void write(int addr, byte[] src) { write(addr, src, 0, src.length); }

    /** off and len count shorts; addr is in bytes. */
    public static void read(int addr, short[] dst, int off, int len) {
        check(addr, dst.length, off, len, 2);
        copy(addr, dst, off * 2, len * 2, false);
    }
    public static void write(int addr, short[] src, int off, int len) {
        check(addr, src.length, off, len, 2);
        copy(addr, src, off * 2, len * 2, true);
    }
    public static void read(int addr, short[] dst) { read(addr, dst, 0, dst.length); }
    public static void write(int addr, short[] src) { write(addr, src, 0, src.length); }

    /** off and len count ints; addr is in bytes. */
    public static void read(int addr, int[] dst, int off, int len) {
        check(addr, dst.length, off, len, 4);
        copy(addr, dst, off * 4, len * 4, false);
    }
    public static void write(int addr, int[] src, int off, int len) {
        check(addr, src.length, off, len, 4);
        copy(addr, src, off * 4, len * 4, true);
    }
    public static void read(int addr, int[] dst) { read(addr, dst, 0, dst.length); }
    public static void write(int addr, int[] src) { write(addr, src, 0, src.length); }

    public static int readByte(int addr) {
        byte[] b = new byte[1];
        read(addr, b, 0, 1);
        return b[0] & 0xFF;
    }
    public static void writeByte(int addr, int v) { write(addr, new byte[] {(byte) v}, 0, 1); }

    public static int readInt(int addr) {
        int[] v = new int[1];
        read(addr, v, 0, 1);
        return v[0];
    }
    public static void writeInt(int addr, int v) { write(addr, new int[] {v}, 0, 1); }

    /** Fill len bytes starting at addr with value. */
    public static void fill(int addr, int len, int value) {
        byte[] b = new byte[len < 512 ? Math.max(len, 1) : 512];
        java.util.Arrays.fill(b, (byte) value);
        while (len > 0) {
            int n = Math.min(len, b.length);
            write(addr, b, 0, n);
            addr += n;
            len -= n;
        }
    }
}
