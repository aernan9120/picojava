package java.io;

import java.nio.charset.Charset;

public class InputStreamReader extends Reader {
    private final InputStream in;
    private final boolean utf8;
    private final Charset cs;
    private int pending = -1;   /* pending low surrogate */

    public InputStreamReader(InputStream in) {
        super(in);
        this.in = in;
        this.cs = Charset.defaultCharset();
        this.utf8 = true;
    }
    public InputStreamReader(InputStream in, String charsetName) throws UnsupportedEncodingException {
        super(in);
        this.in = in;
        this.cs = Charset.lookup(charsetName);
        this.utf8 = cs.name().equals("UTF-8");
    }
    public InputStreamReader(InputStream in, Charset cs) {
        super(in);
        this.in = in;
        this.cs = cs;
        this.utf8 = cs.name().equals("UTF-8");
    }
    public String getEncoding() { return cs.name(); }
    private int readChar() throws IOException {
        if (pending >= 0) { int p = pending; pending = -1; return p; }
        int b = in.read();
        if (b < 0) return -1;
        if (!utf8) {
            if (cs.name().startsWith("UTF-16")) {
                int b2 = in.read();
                if (b2 < 0) return -1;
                return cs.name().endsWith("LE") ? ((b2 << 8) | b) : ((b << 8) | b2);
            }
            return cs.decode(new byte[] {(byte) b}, 0, 1)[0];
        }
        if (b < 0x80) return b;
        int need, cp;
        if ((b & 0xE0) == 0xC0) { need = 1; cp = b & 0x1F; }
        else if ((b & 0xF0) == 0xE0) { need = 2; cp = b & 0x0F; }
        else if ((b & 0xF8) == 0xF0) { need = 3; cp = b & 0x07; }
        else return 0xFFFD;
        for (int i = 0; i < need; i++) {
            int c = in.read();
            if (c < 0) return 0xFFFD;
            cp = (cp << 6) | (c & 0x3F);
        }
        if (cp >= 0x10000) {
            pending = Character.lowSurrogate(cp);
            return Character.highSurrogate(cp);
        }
        return cp;
    }
    public int read() throws IOException { return readChar(); }
    public int read(char[] cbuf, int off, int len) throws IOException {
        if (len == 0) return 0;
        int n = 0;
        while (n < len) {
            if (n > 0 && pending < 0 && in.available() <= 0) break;
            int c = readChar();
            if (c < 0) break;
            cbuf[off + n++] = (char) c;
        }
        return n == 0 ? -1 : n;
    }
    public boolean ready() throws IOException { return pending >= 0 || in.available() > 0; }
    public void close() throws IOException { in.close(); }
}
