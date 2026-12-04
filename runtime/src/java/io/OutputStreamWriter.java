package java.io;

import java.nio.charset.Charset;

public class OutputStreamWriter extends Writer {
    private final OutputStream out;
    private final Charset cs;
    public OutputStreamWriter(OutputStream out) { super(out); this.out = out; this.cs = Charset.defaultCharset(); }
    public OutputStreamWriter(OutputStream out, String charsetName) throws UnsupportedEncodingException {
        super(out);
        this.out = out;
        this.cs = Charset.lookup(charsetName);
    }
    public OutputStreamWriter(OutputStream out, Charset cs) { super(out); this.out = out; this.cs = cs; }
    public String getEncoding() { return cs.name(); }
    public void write(char[] cbuf, int off, int len) throws IOException {
        byte[] b = cs.encode(cbuf, off, len);
        out.write(b, 0, b.length);
    }
    public void write(String str, int off, int len) throws IOException {
        char[] c = new char[len];
        str.getChars(off, off + len, c, 0);
        write(c, 0, len);
    }
    public void flush() throws IOException { out.flush(); }
    public void close() throws IOException { out.close(); }
}
