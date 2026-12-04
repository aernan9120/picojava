package java.io;

import picocalc.internal.NativeIO;

public class FileOutputStream extends OutputStream {
    private final int handle;
    private boolean closed;

    public FileOutputStream(String name) throws FileNotFoundException { this(new File(name), false); }
    public FileOutputStream(String name, boolean append) throws FileNotFoundException { this(new File(name), append); }
    public FileOutputStream(File file) throws FileNotFoundException { this(file, false); }
    public FileOutputStream(File file, boolean append) throws FileNotFoundException {
        String p = file.getAbsolutePath();
        if (NativeIO.isDirectory(p)) throw new FileNotFoundException(file.getPath() + " (Is a directory)");
        handle = NativeIO.open(p, NativeIO.WRITE | NativeIO.CREATE | (append ? NativeIO.APPEND : NativeIO.TRUNC));
        if (handle < 0) throw new FileNotFoundException(file.getPath() + " (cannot open for writing)");
    }
    public void write(int b) throws IOException { write(new byte[] {(byte) b}, 0, 1); }
    public void write(byte[] b, int off, int len) throws IOException {
        if (closed) throw new IOException("Stream Closed");
        NativeIO.write(handle, b, off, len);
    }
    public void flush() throws IOException { if (!closed) NativeIO.flush(handle); }
    public void close() throws IOException {
        if (closed) return;
        closed = true;
        NativeIO.close(handle);
    }
    public final FileDescriptor getFD() { FileDescriptor fd = new FileDescriptor(); fd.handle = handle; return fd; }
}
