package java.io;

public class CharArrayReader extends Reader {
    protected char[] buf;
    protected int pos, markedPos, count;
    public CharArrayReader(char[] buf) { this(buf, 0, buf.length); }
    public CharArrayReader(char[] buf, int offset, int length) {
        this.buf = buf;
        this.pos = offset;
        this.count = Math.min(offset + length, buf.length);
        this.markedPos = offset;
    }
    public int read() { return pos >= count ? -1 : buf[pos++]; }
    public int read(char[] b, int off, int len) {
        if (pos >= count) return -1;
        int n = Math.min(len, count - pos);
        System.arraycopy(buf, pos, b, off, n);
        pos += n;
        return n;
    }
    public boolean ready() { return count - pos > 0; }
    public boolean markSupported() { return true; }
    public void mark(int readAheadLimit) { markedPos = pos; }
    public void reset() { pos = markedPos; }
    public void close() {}
}
