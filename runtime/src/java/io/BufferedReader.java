package java.io;

import java.util.ArrayList;
import java.util.List;
import java.util.stream.Stream;

public class BufferedReader extends Reader {
    private Reader in;
    private char[] cb;
    private int nChars, nextChar;
    private boolean skipLF;
    private int markedChar = -1, readAheadLimit;
    private boolean markedSkipLF;

    public BufferedReader(Reader in, int sz) {
        super(in);
        if (sz <= 0) throw new IllegalArgumentException("Buffer size <= 0");
        this.in = in;
        cb = new char[sz];
    }
    public BufferedReader(Reader in) { this(in, 1024); }
    private void ensureOpen() throws IOException { if (in == null) throw new IOException("Stream closed"); }
    private void fill() throws IOException {
        int dst;
        if (markedChar <= -1) {
            dst = 0;
        } else {
            int delta = nextChar - markedChar;
            if (delta >= readAheadLimit) {
                markedChar = -2;
                readAheadLimit = 0;
                dst = 0;
            } else {
                if (readAheadLimit <= cb.length) {
                    System.arraycopy(cb, markedChar, cb, 0, delta);
                } else {
                    char[] ncb = new char[readAheadLimit];
                    System.arraycopy(cb, markedChar, ncb, 0, delta);
                    cb = ncb;
                }
                markedChar = 0;
                dst = delta;
            }
            nextChar = nChars = delta;
        }
        int n;
        do {
            n = in.read(cb, dst, cb.length - dst);
        } while (n == 0);
        if (n > 0) {
            nChars = dst + n;
            nextChar = dst;
        }
    }
    public int read() throws IOException {
        synchronized (lock) {
            ensureOpen();
            for (;;) {
                if (nextChar >= nChars) {
                    fill();
                    if (nextChar >= nChars) return -1;
                }
                if (skipLF) {
                    skipLF = false;
                    if (cb[nextChar] == '\n') { nextChar++; continue; }
                }
                return cb[nextChar++];
            }
        }
    }
    public int read(char[] cbuf, int off, int len) throws IOException {
        synchronized (lock) {
            ensureOpen();
            if (len == 0) return 0;
            if (nextChar >= nChars) {
                fill();
                if (nextChar >= nChars) return -1;
            }
            if (skipLF) {
                skipLF = false;
                if (cb[nextChar] == '\n') {
                    nextChar++;
                    if (nextChar >= nChars) fill();
                    if (nextChar >= nChars) return -1;
                }
            }
            int n = Math.min(len, nChars - nextChar);
            System.arraycopy(cb, nextChar, cbuf, off, n);
            nextChar += n;
            return n;
        }
    }
    public String readLine() throws IOException {
        StringBuilder s = null;
        int startChar;
        synchronized (lock) {
            ensureOpen();
            boolean omitLF = skipLF;
            for (;;) {
                if (nextChar >= nChars) fill();
                if (nextChar >= nChars) {
                    if (s != null && s.length() > 0) return s.toString();
                    return null;
                }
                boolean eol = false;
                char c = 0;
                int i;
                if (omitLF && (cb[nextChar] == '\n')) nextChar++;
                skipLF = false;
                omitLF = false;
                for (i = nextChar; i < nChars; i++) {
                    c = cb[i];
                    if ((c == '\n') || (c == '\r')) { eol = true; break; }
                }
                startChar = nextChar;
                nextChar = i;
                if (eol) {
                    String str;
                    if (s == null) str = new String(cb, startChar, i - startChar);
                    else {
                        s.append(cb, startChar, i - startChar);
                        str = s.toString();
                    }
                    nextChar++;
                    if (c == '\r') skipLF = true;
                    return str;
                }
                if (s == null) s = new StringBuilder(80);
                s.append(cb, startChar, i - startChar);
            }
        }
    }
    public long skip(long n) throws IOException {
        long r = n;
        while (r > 0 && read() >= 0) r--;
        return n - r;
    }
    public boolean ready() throws IOException {
        synchronized (lock) {
            ensureOpen();
            return (nextChar < nChars) || in.ready();
        }
    }
    public boolean markSupported() { return true; }
    public void mark(int readAheadLimit) throws IOException {
        synchronized (lock) {
            ensureOpen();
            this.readAheadLimit = readAheadLimit;
            markedChar = nextChar;
            markedSkipLF = skipLF;
        }
    }
    public void reset() throws IOException {
        synchronized (lock) {
            ensureOpen();
            if (markedChar < 0) throw new IOException((markedChar == -2) ? "Mark invalid" : "Stream not marked");
            nextChar = markedChar;
            skipLF = markedSkipLF;
        }
    }
    public void close() throws IOException {
        synchronized (lock) {
            if (in == null) return;
            try { in.close(); } finally { in = null; cb = null; }
        }
    }
    public Stream<String> lines() {
        List<String> l = new ArrayList<>();
        try {
            String s;
            while ((s = readLine()) != null) l.add(s);
        } catch (IOException e) {
            throw new UncheckedIOException(e);
        }
        return l.stream();
    }
}
