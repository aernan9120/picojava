package java.io;

import picocalc.internal.NativeIO;

public class FileInputStream extends InputStream {
    private int handle;
    private final String path;
    private boolean closed;

    public FileInputStream(String name) throws FileNotFoundException { this(name == null ? null : new File(name)); }
    public FileInputStream(File file) throws FileNotFoundException {
        if (file == null) throw new NullPointerException();
        path = file.getAbsolutePath();
        if (NativeIO.isDirectory(path)) throw new FileNotFoundException(file.getPath() + " (Is a directory)");
        handle = NativeIO.open(path, NativeIO.READ);
        if (handle < 0) throw new FileNotFoundException(file.getPath() + " (No such file or directory)");
    }
    public FileInputStream(FileDescriptor fd) { throw new UnsupportedOperationException(); }
    private void ensureOpen() throws IOException { if (closed) throw new IOException("Stream Closed"); }
    public int read() throws IOException {
        byte[] b = new byte[1];
        int n = read(b, 0, 1);
        return n <= 0 ? -1 : b[0] & 0xff;
    }
    public int read(byte[] b, int off, int len) throws IOException {
        ensureOpen();
        return NativeIO.read(handle, b, off, len);
    }
    public long skip(long n) throws IOException {
        ensureOpen();
        long pos = NativeIO.tell(handle), size = NativeIO.size(handle);
        long np = Math.min(size, pos + Math.max(0, n));
        NativeIO.seek(handle, np);
        return np - pos;
    }
    public int available() throws IOException {
        ensureOpen();
        return (int) Math.min(Integer.MAX_VALUE, NativeIO.size(handle) - NativeIO.tell(handle));
    }
    public void close() throws IOException {
        if (closed) return;
        closed = true;
        NativeIO.close(handle);
    }
    public final FileDescriptor getFD() { FileDescriptor fd = new FileDescriptor(); fd.handle = handle; return fd; }
}
