package java.io;

public class PushbackReader extends Reader {
    private final Reader in;
    private final char[] buf;
    private int pos;
    public PushbackReader(Reader in, int size) { super(in); this.in = in; buf = new char[size]; pos = size; }
    public PushbackReader(Reader in) { this(in, 1); }
    public int read() throws IOException { return pos < buf.length ? buf[pos++] : in.read(); }
    public int read(char[] cbuf, int off, int len) throws IOException {
        if (len == 0) return 0;
        int n = 0;
        while (pos < buf.length && n < len) cbuf[off + n++] = buf[pos++];
        if (n < len) {
            int r = in.read(cbuf, off + n, len - n);
            if (r < 0) return n == 0 ? -1 : n;
            n += r;
        }
        return n;
    }
    public void unread(int c) throws IOException {
        if (pos == 0) throw new IOException("Pushback buffer overflow");
        buf[--pos] = (char) c;
    }
    public boolean ready() throws IOException { return pos < buf.length || in.ready(); }
    public void close() throws IOException { in.close(); }
}
