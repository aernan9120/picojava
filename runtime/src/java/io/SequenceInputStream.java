package java.io;

public class SequenceInputStream extends InputStream {
    private InputStream a, b;
    public SequenceInputStream(InputStream s1, InputStream s2) { a = s1; b = s2; }
    public int read() throws IOException {
        while (a != null) {
            int c = a.read();
            if (c >= 0) return c;
            a.close();
            a = b;
            b = null;
        }
        return -1;
    }
    public void close() throws IOException {
        if (a != null) a.close();
        if (b != null) b.close();
    }
}
