package java.nio.charset;

import java.io.UnsupportedEncodingException;

/** Minimal charset support: UTF-8, ISO-8859-1, US-ASCII, UTF-16 (BE/LE). */
public abstract class Charset implements Comparable<Charset> {
    private final String name;
    protected Charset(String name) { this.name = name; }
    public final String name() { return name; }
    public String displayName() { return name; }
    public String toString() { return name; }
    public int compareTo(Charset that) { return name.compareToIgnoreCase(that.name); }
    public abstract char[] decode(byte[] b, int off, int len);
    public abstract byte[] encode(char[] c, int off, int len);
    public static Charset defaultCharset() { return StandardCharsets.UTF_8; }
    public static Charset forName(String name) {
        try {
            return lookup(name);
        } catch (UnsupportedEncodingException e) {
            throw new UnsupportedCharsetException(name);
        }
    }
    public static boolean isSupported(String name) {
        try { lookup(name); return true; } catch (UnsupportedEncodingException e) { return false; }
    }
    public static Charset lookup(String name) throws UnsupportedEncodingException {
        String n = name.toUpperCase().replace('_', '-');
        if (n.equals("UTF-8") || n.equals("UTF8")) return StandardCharsets.UTF_8;
        if (n.equals("ISO-8859-1") || n.equals("LATIN1") || n.equals("ISO8859-1")) return StandardCharsets.ISO_8859_1;
        if (n.equals("US-ASCII") || n.equals("ASCII")) return StandardCharsets.US_ASCII;
        if (n.equals("UTF-16") || n.equals("UTF-16BE")) return StandardCharsets.UTF_16BE;
        if (n.equals("UTF-16LE")) return StandardCharsets.UTF_16LE;
        throw new UnsupportedEncodingException(name);
    }

    public static char[] decodeUTF8(byte[] b, int off, int len) {
        char[] out = new char[len];
        int n = 0, end = off + len, i = off;
        while (i < end) {
            int c = b[i++] & 0xff;
            if (c < 0x80) {
                out[n++] = (char) c;
            } else if ((c & 0xE0) == 0xC0 && i < end) {
                out[n++] = (char) (((c & 0x1F) << 6) | (b[i++] & 0x3F));
            } else if ((c & 0xF0) == 0xE0 && i + 1 < end) {
                out[n++] = (char) (((c & 0x0F) << 12) | ((b[i] & 0x3F) << 6) | (b[i + 1] & 0x3F));
                i += 2;
            } else if ((c & 0xF8) == 0xF0 && i + 2 < end) {
                int cp = ((c & 0x07) << 18) | ((b[i] & 0x3F) << 12) | ((b[i + 1] & 0x3F) << 6) | (b[i + 2] & 0x3F);
                i += 3;
                if (n + 2 > out.length) { char[] o2 = new char[out.length + 8]; System.arraycopy(out, 0, o2, 0, n); out = o2; }
                out[n++] = Character.highSurrogate(cp);
                out[n++] = Character.lowSurrogate(cp);
            } else {
                out[n++] = '�';
            }
        }
        if (n == out.length) return out;
        char[] r = new char[n];
        System.arraycopy(out, 0, r, 0, n);
        return r;
    }
    public static byte[] encodeUTF8(char[] c, int off, int len) {
        int n = 0;
        for (int i = off; i < off + len; i++) {
            char ch = c[i];
            if (ch < 0x80) n++;
            else if (ch < 0x800) n += 2;
            else if (Character.isHighSurrogate(ch) && i + 1 < off + len && Character.isLowSurrogate(c[i + 1])) { n += 4; i++; }
            else n += 3;
        }
        byte[] out = new byte[n];
        int k = 0;
        for (int i = off; i < off + len; i++) {
            char ch = c[i];
            if (ch < 0x80) out[k++] = (byte) ch;
            else if (ch < 0x800) {
                out[k++] = (byte) (0xC0 | (ch >> 6));
                out[k++] = (byte) (0x80 | (ch & 0x3F));
            } else if (Character.isHighSurrogate(ch) && i + 1 < off + len && Character.isLowSurrogate(c[i + 1])) {
                int cp = Character.toCodePoint(ch, c[++i]);
                out[k++] = (byte) (0xF0 | (cp >> 18));
                out[k++] = (byte) (0x80 | ((cp >> 12) & 0x3F));
                out[k++] = (byte) (0x80 | ((cp >> 6) & 0x3F));
                out[k++] = (byte) (0x80 | (cp & 0x3F));
            } else {
                out[k++] = (byte) (0xE0 | (ch >> 12));
                out[k++] = (byte) (0x80 | ((ch >> 6) & 0x3F));
                out[k++] = (byte) (0x80 | (ch & 0x3F));
            }
        }
        return out;
    }
}
