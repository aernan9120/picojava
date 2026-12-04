package java.io;

import java.util.Formatter;
import java.util.Locale;

public class PrintStream extends FilterOutputStream implements Appendable, Closeable {
    private final boolean autoFlush;
    private boolean trouble = false;
    private PrintStream redirect;
    private final String encoding;
    private final boolean utf8;

    public PrintStream(OutputStream out) { this(out, false); }
    public PrintStream(OutputStream out, boolean autoFlush) { super(out); this.autoFlush = autoFlush; encoding = "UTF-8"; utf8 = true; }
    public PrintStream(OutputStream out, boolean autoFlush, String encoding) throws UnsupportedEncodingException {
        super(out);
        this.autoFlush = autoFlush;
        java.nio.charset.Charset.lookup(encoding);
        this.encoding = encoding;
        this.utf8 = encoding.equalsIgnoreCase("UTF-8") || encoding.equalsIgnoreCase("UTF8");
    }
    public PrintStream(String fileName) throws FileNotFoundException { this(new BufferedOutputStream(new FileOutputStream(fileName)), false); }
    public PrintStream(File file) throws FileNotFoundException { this(new BufferedOutputStream(new FileOutputStream(file)), false); }

    /** Internal: used by System.setOut/setErr (System.out is final). */
    public void redirect(PrintStream target) { this.redirect = target == this ? null : target; }

    public void flush() {
        if (redirect != null) { redirect.flush(); return; }
        synchronized (this) {
            try { out.flush(); } catch (IOException x) { trouble = true; }
        }
    }
    public void close() {
        synchronized (this) {
            try { out.close(); } catch (IOException x) { trouble = true; }
        }
    }
    public boolean checkError() { flush(); return trouble; }
    protected void setError() { trouble = true; }
    protected void clearError() { trouble = false; }

    public void write(int b) {
        if (redirect != null) { redirect.write(b); return; }
        try {
            synchronized (this) {
                out.write(b);
                if ((b == '\n') && autoFlush) out.flush();
            }
        } catch (IOException x) {
            trouble = true;
        }
    }
    public void write(byte[] buf, int off, int len) {
        if (redirect != null) { redirect.write(buf, off, len); return; }
        try {
            synchronized (this) {
                out.write(buf, off, len);
                if (autoFlush) out.flush();
            }
        } catch (IOException x) {
            trouble = true;
        }
    }
    public void write(byte[] buf) throws IOException { write(buf, 0, buf.length); }
    public void writeBytes(byte[] buf) { write(buf, 0, buf.length); }

    private void writeStr(String s) {
        if (redirect != null) { redirect.print(s); return; }
        byte[] b;
        if (utf8) {
            b = s.getBytes();   /* direct UTF-8 encoder, no charset lookup */
        } else {
            try {
                b = s.getBytes(encoding);
            } catch (UnsupportedEncodingException e) {
                b = s.getBytes();
            }
        }
        try {
            synchronized (this) {
                out.write(b, 0, b.length);
                if (autoFlush) out.flush();
            }
        } catch (IOException x) {
            trouble = true;
        }
    }
    public void print(boolean b) { writeStr(String.valueOf(b)); }
    public void print(char c) { writeStr(String.valueOf(c)); }
    public void print(int i) { writeStr(String.valueOf(i)); }
    public void print(long l) { writeStr(String.valueOf(l)); }
    public void print(float f) { writeStr(String.valueOf(f)); }
    public void print(double d) { writeStr(String.valueOf(d)); }
    public void print(char[] s) { writeStr(new String(s)); }
    public void print(String s) { writeStr(String.valueOf(s)); }
    public void print(Object obj) { writeStr(String.valueOf(obj)); }
    public void println() { writeStr("\n"); }
    public void println(boolean x) { writeStr(String.valueOf(x) + "\n"); }
    public void println(char x) { writeStr(String.valueOf(x) + "\n"); }
    public void println(int x) { writeStr(String.valueOf(x) + "\n"); }
    public void println(long x) { writeStr(String.valueOf(x) + "\n"); }
    public void println(float x) { writeStr(String.valueOf(x) + "\n"); }
    public void println(double x) { writeStr(String.valueOf(x) + "\n"); }
    public void println(char[] x) { writeStr(new String(x) + "\n"); }
    public void println(String x) { writeStr(String.valueOf(x) + "\n"); }
    public void println(Object x) { writeStr(String.valueOf(x) + "\n"); }
    public PrintStream printf(String format, Object... args) { return format(format, args); }
    public PrintStream printf(Locale l, String format, Object... args) { return format(format, args); }
    public PrintStream format(String format, Object... args) { writeStr(new Formatter().format(format, args).toString()); return this; }
    public PrintStream format(Locale l, String format, Object... args) { return format(format, args); }
    public PrintStream append(CharSequence csq) { print(String.valueOf(csq)); return this; }
    public PrintStream append(CharSequence csq, int start, int end) {
        if (csq == null) csq = "null";
        return append(csq.subSequence(start, end));
    }
    public PrintStream append(char c) { print(c); return this; }
}
