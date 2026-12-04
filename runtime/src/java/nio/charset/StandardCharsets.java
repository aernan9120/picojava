package java.nio.charset;

public final class StandardCharsets {
    private StandardCharsets() {}
    public static final Charset UTF_8 = new Charset("UTF-8") {
        public char[] decode(byte[] b, int off, int len) { return decodeUTF8(b, off, len); }
        public byte[] encode(char[] c, int off, int len) { return encodeUTF8(c, off, len); }
    };
    public static final Charset ISO_8859_1 = new Charset("ISO-8859-1") {
        public char[] decode(byte[] b, int off, int len) {
            char[] r = new char[len];
            for (int i = 0; i < len; i++) r[i] = (char) (b[off + i] & 0xff);
            return r;
        }
        public byte[] encode(char[] c, int off, int len) {
            byte[] r = new byte[len];
            for (int i = 0; i < len; i++) r[i] = (byte) (c[off + i] < 256 ? c[off + i] : '?');
            return r;
        }
    };
    public static final Charset US_ASCII = new Charset("US-ASCII") {
        public char[] decode(byte[] b, int off, int len) {
            char[] r = new char[len];
            for (int i = 0; i < len; i++) r[i] = b[off + i] >= 0 ? (char) b[off + i] : '�';
            return r;
        }
        public byte[] encode(char[] c, int off, int len) {
            byte[] r = new byte[len];
            for (int i = 0; i < len; i++) r[i] = (byte) (c[off + i] < 128 ? c[off + i] : '?');
            return r;
        }
    };
    public static final Charset UTF_16BE = new Charset("UTF-16BE") {
        public char[] decode(byte[] b, int off, int len) {
            char[] r = new char[len / 2];
            for (int i = 0; i < r.length; i++) r[i] = (char) (((b[off + 2 * i] & 0xff) << 8) | (b[off + 2 * i + 1] & 0xff));
            return r;
        }
        public byte[] encode(char[] c, int off, int len) {
            byte[] r = new byte[len * 2];
            for (int i = 0; i < len; i++) { r[2 * i] = (byte) (c[off + i] >> 8); r[2 * i + 1] = (byte) c[off + i]; }
            return r;
        }
    };
    public static final Charset UTF_16LE = new Charset("UTF-16LE") {
        public char[] decode(byte[] b, int off, int len) {
            char[] r = new char[len / 2];
            for (int i = 0; i < r.length; i++) r[i] = (char) (((b[off + 2 * i + 1] & 0xff) << 8) | (b[off + 2 * i] & 0xff));
            return r;
        }
        public byte[] encode(char[] c, int off, int len) {
            byte[] r = new byte[len * 2];
            for (int i = 0; i < len; i++) { r[2 * i + 1] = (byte) (c[off + i] >> 8); r[2 * i] = (byte) c[off + i]; }
            return r;
        }
    };
    public static final Charset UTF_16 = UTF_16BE;
}
