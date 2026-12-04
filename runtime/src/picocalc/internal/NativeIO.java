package picocalc.internal;

/** Native file system / console access (SD card on the PicoCalc). */
public final class NativeIO {
    private NativeIO() {}
    public static final int READ = 1, WRITE = 2, APPEND = 4, CREATE = 8, TRUNC = 16;

    public static native int open(String path, int flags);
    public static native void close(int h);
    public static native int read(int h, byte[] b, int off, int len) throws java.io.IOException;
    public static native void write(int h, byte[] b, int off, int len) throws java.io.IOException;
    public static native void seek(int h, long pos) throws java.io.IOException;
    public static native long tell(int h);
    public static native long size(int h);
    public static native void flush(int h);
    public static native boolean exists(String path);
    public static native boolean isDirectory(String path);
    public static native long length(String path);
    public static native long lastModified(String path);
    public static native boolean delete(String path);
    public static native boolean mkdir(String path);
    public static native boolean rename(String from, String to);
    public static native String[] list(String path);
    public static native long freeSpace();
    public static native long totalSpace();
    public static native String normalize(String path);

    public static native void consoleWrite(byte[] b, int off, int len);
    public static native void consoleFlush();
    public static native int consoleRead(byte[] b, int off, int len) throws java.io.IOException;
    public static native int consoleAvailable();
}
