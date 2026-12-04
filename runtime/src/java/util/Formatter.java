package java.util;

import java.io.Closeable;
import java.io.Flushable;
import java.io.IOException;

/** printf-style formatting (subset: b h s c d o x e f g a % n, flags -#+ 0,(). */
public final class Formatter implements Closeable, Flushable {
    private final Appendable a;

    public Formatter() { a = new StringBuilder(); }
    public Formatter(Appendable a) { this.a = a == null ? new StringBuilder() : a; }
    public Formatter(Locale l) { this(); }
    public Appendable out() { return a; }
    public Locale locale() { return Locale.US; }
    public String toString() { return a.toString(); }
    public void flush() {}
    public void close() {}

    private static native String fmtDouble(double v, char conv, int precision, boolean alt);

    public Formatter format(Locale l, String format, Object... args) { return format(format, args); }
    public Formatter format(String format, Object... args) {
        StringBuilder sb = new StringBuilder();
        int ordinary = 0, lastIndex = -1;
        int n = format.length();
        int i = 0;
        while (i < n) {
            char c = format.charAt(i);
            if (c != '%') { sb.append(c); i++; continue; }
            int start = i++;
            if (i >= n) throw new UnknownFormatConversionException("%");
            /* argument index */
            int argIndex = -1;
            int j = i;
            while (j < n && Character.isDigit(format.charAt(j))) j++;
            if (j < n && format.charAt(j) == '$' && j > i) {
                argIndex = Integer.parseInt(format.substring(i, j)) - 1;
                i = j + 1;
            } else if (i < n && format.charAt(i) == '<') {
                argIndex = -2;
                i++;
            }
            /* flags */
            boolean left = false, alt = false, plus = false, space = false, zero = false, group = false, paren = false;
            loop:
            while (i < n) {
                switch (format.charAt(i)) {
                    case '-': left = true; break;
                    case '#': alt = true; break;
                    case '+': plus = true; break;
                    case ' ': space = true; break;
                    case '0': zero = true; break;
                    case ',': group = true; break;
                    case '(': paren = true; break;
                    default: break loop;
                }
                i++;
            }
            int width = -1;
            j = i;
            while (j < n && Character.isDigit(format.charAt(j))) j++;
            if (j > i) { width = Integer.parseInt(format.substring(i, j)); i = j; }
            int precision = -1;
            if (i < n && format.charAt(i) == '.') {
                i++;
                j = i;
                while (j < n && Character.isDigit(format.charAt(j))) j++;
                if (j == i) throw new IllegalFormatException();
                precision = Integer.parseInt(format.substring(i, j));
                i = j;
            }
            if (i >= n) throw new UnknownFormatConversionException(format.substring(start));
            char conv = format.charAt(i++);
            if (conv == 't' || conv == 'T') {
                if (i < n) i++;
                Object arg = nextArg(args, argIndex, lastIndex, ordinary);
                if (argIndex == -1) ordinary++;
                sb.append(String.valueOf(arg));
                continue;
            }
            if (conv == '%') { pad(sb, "%", width, left, false); continue; }
            if (conv == 'n') { sb.append('\n'); continue; }
            Object arg;
            int idx = argIndex == -2 ? lastIndex : argIndex == -1 ? ordinary++ : argIndex;
            if (idx < 0 || args == null || idx >= args.length) throw new MissingFormatArgumentException("Format specifier '" + format.substring(start, i) + "'");
            arg = args[idx];
            lastIndex = idx;
            boolean upper = Character.isUpperCase(conv);
            String s;
            switch (Character.toLowerCase(conv)) {
                case 'b':
                    s = String.valueOf(arg == null ? false : (arg instanceof Boolean ? (Boolean) arg : true));
                    if (precision >= 0 && precision < s.length()) s = s.substring(0, precision);
                    break;
                case 'h':
                    s = arg == null ? "null" : Integer.toHexString(arg.hashCode());
                    break;
                case 's':
                    if (arg instanceof Formattable) {
                        StringBuilder fb = new StringBuilder();
                        ((Formattable) arg).formatTo(new Formatter(fb), 0, width, precision);
                        s = fb.toString();
                    } else s = String.valueOf(arg);
                    if (precision >= 0 && precision < s.length()) s = s.substring(0, precision);
                    break;
                case 'c':
                    if (arg == null) s = "null";
                    else if (arg instanceof Character) s = String.valueOf((char) (Character) arg);
                    else if (arg instanceof Number) s = new String(Character.toChars(((Number) arg).intValue()));
                    else throw new IllegalFormatConversionException("c != " + arg.getClass().getName());
                    break;
                case 'd': {
                    if (arg == null) { s = "null"; break; }
                    if (!(arg instanceof Integer || arg instanceof Long || arg instanceof Short || arg instanceof Byte || arg instanceof java.math.BigInteger))
                        throw new IllegalFormatConversionException("d != " + arg.getClass().getName());
                    String digits = arg.toString();
                    boolean neg = digits.startsWith("-");
                    if (neg) digits = digits.substring(1);
                    if (group) digits = groupDigits(digits);
                    s = signed(digits, neg, plus, space, paren, zero && !left, width);
                    break;
                }
                case 'o': case 'x': {
                    if (arg == null) { s = "null"; break; }
                    boolean hex = Character.toLowerCase(conv) == 'x';
                    if (arg instanceof Integer) s = hex ? Integer.toHexString((Integer) arg) : Integer.toOctalString((Integer) arg);
                    else if (arg instanceof Long) s = hex ? Long.toHexString((Long) arg) : Long.toOctalString((Long) arg);
                    else if (arg instanceof Short) s = hex ? Integer.toHexString(((Short) arg) & 0xffff) : Integer.toOctalString(((Short) arg) & 0xffff);
                    else if (arg instanceof Byte) s = hex ? Integer.toHexString(((Byte) arg) & 0xff) : Integer.toOctalString(((Byte) arg) & 0xff);
                    else if (arg instanceof java.math.BigInteger) s = ((java.math.BigInteger) arg).toString(hex ? 16 : 8);
                    else throw new IllegalFormatConversionException(conv + " != " + arg.getClass().getName());
                    String prefix = alt ? (hex ? "0x" : "0") : "";
                    if (zero && !left && width > 0) while (s.length() + prefix.length() < width) s = "0" + s;
                    s = prefix + s;
                    break;
                }
                case 'e': case 'f': case 'g': case 'a': {
                    if (arg == null) { s = "null"; break; }
                    double v;
                    if (arg instanceof Double || arg instanceof Float) v = ((Number) arg).doubleValue();
                    else if (arg instanceof java.math.BigDecimal) v = ((java.math.BigDecimal) arg).doubleValue();
                    else throw new IllegalFormatConversionException(conv + " != " + arg.getClass().getName());
                    if (Double.isNaN(v) || Double.isInfinite(v)) {
                        s = Double.isNaN(v) ? "NaN" : (v > 0 ? (plus ? "+Infinity" : "Infinity") : (paren ? "(Infinity)" : "-Infinity"));
                        break;
                    }
                    char lc = Character.toLowerCase(conv);
                    int prec = precision < 0 ? (lc == 'a' ? -1 : 6) : precision;
                    String digits = fmtDouble(Math.abs(v), lc, prec, alt);
                    boolean neg = v < 0 || (v == 0 && 1 / v < 0);
                    if (group && lc == 'f') {
                        int dot = digits.indexOf('.');
                        String ip = dot < 0 ? digits : digits.substring(0, dot);
                        digits = groupDigits(ip) + (dot < 0 ? "" : digits.substring(dot));
                    }
                    s = signed(digits, neg, plus, space, paren, zero && !left, width);
                    break;
                }
                default:
                    throw new UnknownFormatConversionException(String.valueOf(conv));
            }
            if (upper) s = s.toUpperCase();
            pad(sb, s, width, left, false);
        }
        try {
            a.append(sb);
        } catch (IOException e) {
        }
        return this;
    }

    private static Object nextArg(Object[] args, int argIndex, int lastIndex, int ordinary) {
        int idx = argIndex == -2 ? lastIndex : argIndex == -1 ? ordinary : argIndex;
        if (args == null || idx < 0 || idx >= args.length) throw new MissingFormatArgumentException("missing argument");
        return args[idx];
    }
    private static String groupDigits(String digits) {
        StringBuilder sb = new StringBuilder();
        int len = digits.length();
        for (int k = 0; k < len; k++) {
            if (k > 0 && (len - k) % 3 == 0) sb.append(',');
            sb.append(digits.charAt(k));
        }
        return sb.toString();
    }
    private static String signed(String digits, boolean neg, boolean plus, boolean space, boolean paren, boolean zeroPad, int width) {
        String prefix = neg ? (paren ? "(" : "-") : plus ? "+" : space ? " " : "";
        String suffix = neg && paren ? ")" : "";
        if (zeroPad && width > 0) {
            StringBuilder z = new StringBuilder();
            while (prefix.length() + z.length() + digits.length() + suffix.length() < width) z.append('0');
            return prefix + z + digits + suffix;
        }
        return prefix + digits + suffix;
    }
    private static void pad(StringBuilder sb, String s, int width, boolean left, boolean zero) {
        int padn = width - s.length();
        if (left) sb.append(s);
        for (int k = 0; k < padn; k++) sb.append(' ');
        if (!left) sb.append(s);
    }
}
