package java.util;

import java.io.*;
import java.nio.charset.Charset;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Token scanner over a Reader (keyboard, files, strings). */
public final class Scanner implements Iterator<String>, Closeable {
    private final Reader source;
    private final StringBuilder buf = new StringBuilder();
    private int pos = 0;
    private boolean eof = false;
    private Pattern delimiter = null;   /* null = whitespace */
    private int radix = 10;
    private boolean closed;
    private IOException lastException;

    public Scanner(InputStream source) { this(new InputStreamReader(source)); }
    public Scanner(InputStream source, String charsetName) {
        this(makeReader(source, charsetName));
    }
    private static Reader makeReader(InputStream in, String cs) {
        try { return new InputStreamReader(in, cs); } catch (UnsupportedEncodingException e) { throw new IllegalArgumentException(cs); }
    }
    public Scanner(InputStream source, Charset charset) { this(new InputStreamReader(source, charset)); }
    public Scanner(File source) throws FileNotFoundException { this(new InputStreamReader(new FileInputStream(source))); }
    public Scanner(String source) { this(new StringReader(source)); }
    public Scanner(Readable source) { this((Reader) source); }
    public Scanner(Reader source) { this.source = source; }

    private boolean fill() {
        if (eof) return false;
        char[] c = new char[256];
        try {
            int n = source.read(c, 0, c.length);
            if (n < 0) { eof = true; return false; }
            /* compact */
            if (pos > 4096) { buf.delete(0, pos); pos = 0; }
            buf.append(c, 0, n);
            return true;
        } catch (IOException e) {
            lastException = e;
            eof = true;
            return false;
        }
    }
    private void ensureOpen() { if (closed) throw new IllegalStateException("Scanner closed"); }
    private boolean isDelim(char c) { return Character.isWhitespace(c); }

    /* skip delimiters; returns false if input exhausted */
    private boolean skipDelims() {
        for (;;) {
            if (delimiter == null) {
                while (pos < buf.length() && isDelim(buf.charAt(pos))) pos++;
                if (pos < buf.length()) return true;
                if (!fill()) return false;
            } else {
                while (pos >= buf.length()) if (!fill()) return false;
                Matcher m = delimiter.matcher(buf);
                m.region(pos, buf.length());
                if (m.lookingAt() && m.end() > pos) {
                    if (m.end() == buf.length() && !eof) { if (fill()) continue; }
                    pos = m.end();
                    continue;
                }
                return true;
            }
        }
    }
    /* end index of the token starting at pos (pos must be at a non-delimiter) */
    private int tokenEnd() {
        for (;;) {
            if (delimiter == null) {
                int e = pos;
                while (e < buf.length() && !isDelim(buf.charAt(e))) e++;
                if (e < buf.length() || eof) return e;
                if (!fill()) return buf.length();
            } else {
                Matcher m = delimiter.matcher(buf);
                m.region(pos, buf.length());
                while (m.find()) {
                    if (m.end() > m.start() || m.start() > pos) {
                        if (m.start() > pos) return m.start();
                    }
                }
                if (eof || !fill()) return buf.length();
            }
        }
    }
    private String peekToken() {
        ensureOpen();
        if (!skipDelims()) return null;
        int e = tokenEnd();
        return buf.substring(pos, e);
    }
    public boolean hasNext() { return peekToken() != null; }
    public String next() {
        String t = peekToken();
        if (t == null) throw new NoSuchElementException();
        pos += t.length();
        return t;
    }
    public boolean hasNext(String pattern) { return hasNext(Pattern.compile(pattern)); }
    public boolean hasNext(Pattern pattern) {
        String t = peekToken();
        return t != null && pattern.matcher(t).matches();
    }
    public String next(String pattern) { return next(Pattern.compile(pattern)); }
    public String next(Pattern pattern) {
        String t = peekToken();
        if (t == null) throw new NoSuchElementException();
        if (!pattern.matcher(t).matches()) throw new InputMismatchException(t);
        pos += t.length();
        return t;
    }
    public boolean hasNextLine() {
        ensureOpen();
        while (pos >= buf.length()) if (!fill()) return false;
        return true;
    }
    public String nextLine() {
        ensureOpen();
        for (;;) {
            for (int i = pos; i < buf.length(); i++) {
                char c = buf.charAt(i);
                if (c == '\n' || c == '\r') {
                    String line = buf.substring(pos, i);
                    int skip = 1;
                    if (c == '\r') {
                        if (i + 1 >= buf.length()) fill();
                        if (i + 1 < buf.length() && buf.charAt(i + 1) == '\n') skip = 2;
                    }
                    pos = i + skip;
                    return line;
                }
            }
            if (!fill()) {
                if (pos >= buf.length()) throw new NoSuchElementException("No line found");
                String line = buf.substring(pos);
                pos = buf.length();
                return line;
            }
        }
    }
    public boolean hasNextInt() { String t = peekToken(); if (t == null) return false; try { Integer.parseInt(strip(t), radix); return true; } catch (NumberFormatException e) { return false; } }
    public boolean hasNextInt(int radix) { String t = peekToken(); if (t == null) return false; try { Integer.parseInt(strip(t), radix); return true; } catch (NumberFormatException e) { return false; } }
    public boolean hasNextLong() { String t = peekToken(); if (t == null) return false; try { Long.parseLong(strip(t), radix); return true; } catch (NumberFormatException e) { return false; } }
    public boolean hasNextShort() { return hasNextInt() && Math.abs(Integer.parseInt(strip(peekToken()), radix)) <= 32768; }
    public boolean hasNextByte() { return hasNextInt() && Math.abs(Integer.parseInt(strip(peekToken()), radix)) <= 128; }
    public boolean hasNextDouble() { String t = peekToken(); if (t == null) return false; try { Double.parseDouble(strip(t)); return true; } catch (NumberFormatException e) { return false; } }
    public boolean hasNextFloat() { return hasNextDouble(); }
    public boolean hasNextBoolean() { String t = peekToken(); return t != null && (t.equalsIgnoreCase("true") || t.equalsIgnoreCase("false")); }
    public boolean hasNextBigInteger() { return hasNextLong(); }
    private static String strip(String t) { return t.replace(",", ""); }
    private <T> T num(java.util.function.Function<String, T> f) {
        String t = peekToken();
        if (t == null) throw new NoSuchElementException();
        try {
            T v = f.apply(strip(t));
            pos += t.length();
            return v;
        } catch (NumberFormatException e) {
            throw new InputMismatchException("For input string: \"" + t + "\"");
        }
    }
    public int nextInt() { return num(s -> Integer.parseInt(s, radix)); }
    public int nextInt(int radix) { return num(s -> Integer.parseInt(s, radix)); }
    public long nextLong() { return num(s -> Long.parseLong(s, radix)); }
    public long nextLong(int radix) { return num(s -> Long.parseLong(s, radix)); }
    public short nextShort() { return num(s -> Short.parseShort(s, radix)); }
    public byte nextByte() { return num(s -> Byte.parseByte(s, radix)); }
    public double nextDouble() { return num(Double::parseDouble); }
    public float nextFloat() { return num(Float::parseFloat); }
    public java.math.BigInteger nextBigInteger() { return num(java.math.BigInteger::new); }
    public java.math.BigDecimal nextBigDecimal() { return num(java.math.BigDecimal::new); }
    public boolean nextBoolean() {
        String t = next();
        if (t.equalsIgnoreCase("true")) return true;
        if (t.equalsIgnoreCase("false")) return false;
        throw new InputMismatchException(t);
    }
    public Scanner useDelimiter(String pattern) { delimiter = Pattern.compile(pattern); return this; }
    public Scanner useDelimiter(Pattern pattern) { delimiter = pattern; return this; }
    public Pattern delimiter() { return delimiter == null ? Pattern.compile("\\p{javaWhitespace}+") : delimiter; }
    public Scanner useRadix(int radix) { this.radix = radix; return this; }
    public int radix() { return radix; }
    public Scanner useLocale(Locale locale) { return this; }
    public Scanner skip(String pattern) { return skip(Pattern.compile(pattern)); }
    public Scanner skip(Pattern pattern) {
        while (pos >= buf.length()) if (!fill()) throw new NoSuchElementException();
        Matcher m = pattern.matcher(buf);
        m.region(pos, buf.length());
        if (!m.lookingAt()) throw new NoSuchElementException();
        pos = m.end();
        return this;
    }
    public String findInLine(String pattern) { return findInLine(Pattern.compile(pattern)); }
    public String findInLine(Pattern pattern) {
        while (buf.indexOf("\n", pos) < 0 && fill()) {}
        int eol = buf.indexOf("\n", pos);
        if (eol < 0) eol = buf.length();
        Matcher m = pattern.matcher(buf);
        m.region(pos, eol);
        if (m.find()) {
            pos = m.end();
            return m.group();
        }
        return null;
    }
    public java.util.stream.Stream<String> tokens() {
        List<String> l = new ArrayList<>();
        while (hasNext()) l.add(next());
        return l.stream();
    }
    public IOException ioException() { return lastException; }
    public void remove() { throw new UnsupportedOperationException(); }
    public void close() {
        if (closed) return;
        closed = true;
        try {
            if (!(source instanceof InputStreamReader) || !isSystemIn()) source.close();
        } catch (IOException e) {
            lastException = e;
        }
    }
    private boolean isSystemIn() { return true; }
    public String toString() { return "java.util.Scanner[delimiters=" + delimiter() + "][position=" + pos + "]"; }
}
