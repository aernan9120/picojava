package java.io;

public class CharArrayWriter extends Writer {
    protected char[] buf;
    protected int count;
    public CharArrayWriter() { this(32); }
    public CharArrayWriter(int initialSize) { buf = new char[initialSize]; }
    public void write(int c) {
        if (count == buf.length) buf = java.util.Arrays.copyOf(buf, buf.length * 2 + 1);
        buf[count++] = (char) c;
    }
    public void write(char[] c, int off, int len) {
        if (count + len > buf.length) buf = java.util.Arrays.copyOf(buf, Math.max(buf.length * 2, count + len));
        System.arraycopy(c, off, buf, count, len);
        count += len;
    }
    public void writeTo(Writer out) throws IOException { out.write(buf, 0, count); }
    public void reset() { count = 0; }
    public char[] toCharArray() { return java.util.Arrays.copyOf(buf, count); }
    public int size() { return count; }
    public String toString() { return new String(buf, 0, count); }
    public void flush() {}
    public void close() {}
}
