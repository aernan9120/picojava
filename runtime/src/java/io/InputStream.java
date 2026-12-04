package java.io;

public abstract class InputStream implements Closeable {
    public InputStream() {}
    public abstract int read() throws IOException;
    public int read(byte[] b) throws IOException { return read(b, 0, b.length); }
    public int read(byte[] b, int off, int len) throws IOException {
        if (off < 0 || len < 0 || len > b.length - off) throw new IndexOutOfBoundsException();
        if (len == 0) return 0;
        int c = read();
        if (c == -1) return -1;
        b[off] = (byte) c;
        int i = 1;
        try {
            for (; i < len; i++) {
                if (i > 0 && available() <= 0) break;
                c = read();
                if (c == -1) break;
                b[off + i] = (byte) c;
            }
        } catch (IOException ee) {
        }
        return i;
    }
    public byte[] readAllBytes() throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        transferTo(out);
        return out.toByteArray();
    }
    public byte[] readNBytes(int len) throws IOException {
        byte[] b = new byte[len];
        int n = readNBytes(b, 0, len);
        return n == len ? b : java.util.Arrays.copyOf(b, n);
    }
    public int readNBytes(byte[] b, int off, int len) throws IOException {
        int n = 0;
        while (n < len) {
            int count = read(b, off + n, len - n);
            if (count < 0) break;
            n += count;
        }
        return n;
    }
    public long skip(long n) throws IOException {
        long remaining = n;
        byte[] skipBuffer = new byte[(int) Math.min(2048, Math.max(n, 1))];
        while (remaining > 0) {
            int nr = read(skipBuffer, 0, (int) Math.min(skipBuffer.length, remaining));
            if (nr < 0) break;
            remaining -= nr;
        }
        return n - remaining;
    }
    public void skipNBytes(long n) throws IOException { skip(n); }
    public int available() throws IOException { return 0; }
    public void close() throws IOException {}
    public synchronized void mark(int readlimit) {}
    public synchronized void reset() throws IOException { throw new IOException("mark/reset not supported"); }
    public boolean markSupported() { return false; }
    public long transferTo(OutputStream out) throws IOException {
        long transferred = 0;
        byte[] buffer = new byte[2048];
        int read;
        while ((read = this.read(buffer, 0, buffer.length)) >= 0) {
            out.write(buffer, 0, read);
            transferred += read;
        }
        return transferred;
    }
    public static InputStream nullInputStream() {
        return new InputStream() { public int read() { return -1; } };
    }
}
