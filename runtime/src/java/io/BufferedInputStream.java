package java.io;

public class BufferedInputStream extends FilterInputStream {
    protected byte[] buf;
    protected int count, pos, markpos = -1, marklimit;

    public BufferedInputStream(InputStream in) { this(in, 4096); }
    public BufferedInputStream(InputStream in, int size) {
        super(in);
        if (size <= 0) throw new IllegalArgumentException("Buffer size <= 0");
        buf = new byte[size];
    }
    private void fill() throws IOException {
        if (markpos < 0) pos = 0;
        else if (pos >= buf.length) {
            if (markpos > 0) {
                int sz = pos - markpos;
                System.arraycopy(buf, markpos, buf, 0, sz);
                pos = sz;
                markpos = 0;
            } else if (buf.length >= marklimit) {
                markpos = -1;
                pos = 0;
            } else {
                byte[] nbuf = new byte[Math.min(pos * 2, marklimit)];
                System.arraycopy(buf, 0, nbuf, 0, pos);
                buf = nbuf;
            }
        }
        count = pos;
        int n = in.read(buf, pos, buf.length - pos);
        if (n > 0) count = n + pos;
    }
    public synchronized int read() throws IOException {
        if (pos >= count) {
            fill();
            if (pos >= count) return -1;
        }
        return buf[pos++] & 0xff;
    }
    public synchronized int read(byte[] b, int off, int len) throws IOException {
        if ((off | len | (off + len) | (b.length - (off + len))) < 0) throw new IndexOutOfBoundsException();
        if (len == 0) return 0;
        int avail = count - pos;
        if (avail <= 0) {
            if (len >= buf.length && markpos < 0) return in.read(b, off, len);
            fill();
            avail = count - pos;
            if (avail <= 0) return -1;
        }
        int cnt = Math.min(avail, len);
        System.arraycopy(buf, pos, b, off, cnt);
        pos += cnt;
        return cnt;
    }
    public synchronized long skip(long n) throws IOException {
        if (n <= 0) return 0;
        long avail = count - pos;
        if (avail <= 0) {
            if (markpos < 0) return in.skip(n);
            fill();
            avail = count - pos;
            if (avail <= 0) return 0;
        }
        long skipped = Math.min(avail, n);
        pos += (int) skipped;
        return skipped;
    }
    public synchronized int available() throws IOException { return (count - pos) + in.available(); }
    public synchronized void mark(int readlimit) { marklimit = readlimit; markpos = pos; }
    public synchronized void reset() throws IOException {
        if (markpos < 0) throw new IOException("Resetting to invalid mark");
        pos = markpos;
    }
    public boolean markSupported() { return true; }
}
