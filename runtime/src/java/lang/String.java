package java.lang;

import java.nio.charset.Charset;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.Formatter;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;
import java.util.regex.Pattern;
import java.util.stream.Stream;
import java.io.UnsupportedEncodingException;

public final class String implements java.io.Serializable, Comparable<String>, CharSequence {
    private final char[] value;
    private int hash;

    private static final char[] EMPTY = new char[0];

    public static final Comparator<String> CASE_INSENSITIVE_ORDER = CaseInsensitive.INSTANCE;

    public String() { value = EMPTY; }
    public String(String original) { value = original.value; hash = original.hash; }
    public String(char[] value) { this.value = value.clone(); }
    public String(char[] value, int offset, int count) {
        checkBounds(offset, count, value.length);
        this.value = new char[count];
        System.arraycopy(value, offset, this.value, 0, count);
    }
    public String(int[] codePoints, int offset, int count) {
        StringBuilder sb = new StringBuilder(count);
        for (int i = 0; i < count; i++) sb.appendCodePoint(codePoints[offset + i]);
        this.value = sb.toString().value;
    }
    public String(byte[] bytes) { this(bytes, 0, bytes.length); }
    public String(byte[] bytes, int offset, int length) { this.value = Charset.decodeUTF8(bytes, offset, length); }
    public String(byte[] bytes, String charsetName) throws UnsupportedEncodingException {
        this(bytes, 0, bytes.length, charsetName);
    }
    public String(byte[] bytes, int offset, int length, String charsetName) throws UnsupportedEncodingException {
        this.value = Charset.lookup(charsetName).decode(bytes, offset, length);
    }
    public String(byte[] bytes, Charset charset) { this.value = charset.decode(bytes, 0, bytes.length); }
    public String(byte[] bytes, int offset, int length, Charset charset) { this.value = charset.decode(bytes, offset, length); }
    @Deprecated
    public String(byte[] ascii, int hibyte) {
        value = new char[ascii.length];
        for (int i = 0; i < ascii.length; i++) value[i] = (char) (((hibyte & 0xff) << 8) | (ascii[i] & 0xff));
    }
    public String(StringBuffer buffer) { this.value = buffer.toString().value; }
    public String(StringBuilder builder) { this.value = builder.toString().value; }
    /* shares the array: internal use only */
    String(char[] v, boolean share) { this.value = v; }

    private static void checkBounds(int offset, int count, int length) {
        if (offset < 0 || count < 0 || offset > length - count)
            throw new StringIndexOutOfBoundsException("offset " + offset + ", count " + count + ", length " + length);
    }

    public int length() { return value.length; }
    public boolean isEmpty() { return value.length == 0; }
    public char charAt(int index) {
        if (index < 0 || index >= value.length)
            throw new StringIndexOutOfBoundsException("index " + index + ", length " + value.length);
        return value[index];
    }
    public int codePointAt(int index) { return Character.codePointAt(value, index); }
    public int codePointBefore(int index) {
        char c2 = value[index - 1];
        if (Character.isLowSurrogate(c2) && index > 1 && Character.isHighSurrogate(value[index - 2]))
            return Character.toCodePoint(value[index - 2], c2);
        return c2;
    }
    public int codePointCount(int beginIndex, int endIndex) {
        int n = 0;
        for (int i = beginIndex; i < endIndex; i++, n++)
            if (Character.isHighSurrogate(value[i]) && i + 1 < endIndex && Character.isLowSurrogate(value[i + 1])) i++;
        return n;
    }
    public void getChars(int srcBegin, int srcEnd, char[] dst, int dstBegin) {
        if (srcBegin < 0 || srcEnd > value.length || srcBegin > srcEnd)
            throw new StringIndexOutOfBoundsException("begin " + srcBegin + ", end " + srcEnd + ", length " + value.length);
        System.arraycopy(value, srcBegin, dst, dstBegin, srcEnd - srcBegin);
    }
    public byte[] getBytes() { return Charset.encodeUTF8(value, 0, value.length); }
    public byte[] getBytes(String charsetName) throws UnsupportedEncodingException {
        return Charset.lookup(charsetName).encode(value, 0, value.length);
    }
    public byte[] getBytes(Charset charset) { return charset.encode(value, 0, value.length); }
    @Deprecated
    public void getBytes(int srcBegin, int srcEnd, byte[] dst, int dstBegin) {
        for (int i = srcBegin; i < srcEnd; i++) dst[dstBegin++] = (byte) value[i];
    }

    public boolean equals(Object anObject) {
        if (this == anObject) return true;
        if (!(anObject instanceof String)) return false;
        char[] v2 = ((String) anObject).value;
        char[] v1 = value;
        int n = v1.length;
        if (n != v2.length) return false;
        for (int i = 0; i < n; i++) if (v1[i] != v2[i]) return false;
        return true;
    }
    public boolean contentEquals(StringBuffer sb) { return contentEquals((CharSequence) sb); }
    public boolean contentEquals(CharSequence cs) {
        int n = value.length;
        if (n != cs.length()) return false;
        for (int i = 0; i < n; i++) if (value[i] != cs.charAt(i)) return false;
        return true;
    }
    public boolean equalsIgnoreCase(String other) {
        return this == other || (other != null && other.value.length == value.length
            && regionMatches(true, 0, other, 0, value.length));
    }
    public int compareTo(String other) {
        char[] v1 = value, v2 = other.value;
        int lim = Math.min(v1.length, v2.length);
        for (int k = 0; k < lim; k++) {
            if (v1[k] != v2[k]) return v1[k] - v2[k];
        }
        return v1.length - v2.length;
    }
    public int compareToIgnoreCase(String str) {
        int n1 = length(), n2 = str.length();
        int min = Math.min(n1, n2);
        for (int i = 0; i < min; i++) {
            char c1 = value[i], c2 = str.value[i];
            if (c1 != c2) {
                c1 = Character.toUpperCase(c1);
                c2 = Character.toUpperCase(c2);
                if (c1 != c2) {
                    c1 = Character.toLowerCase(c1);
                    c2 = Character.toLowerCase(c2);
                    if (c1 != c2) return c1 - c2;
                }
            }
        }
        return n1 - n2;
    }
    public boolean regionMatches(int toffset, String other, int ooffset, int len) {
        return regionMatches(false, toffset, other, ooffset, len);
    }
    public boolean regionMatches(boolean ignoreCase, int toffset, String other, int ooffset, int len) {
        if (ooffset < 0 || toffset < 0 || toffset > (long) value.length - len || ooffset > (long) other.value.length - len)
            return false;
        while (len-- > 0) {
            char c1 = value[toffset++], c2 = other.value[ooffset++];
            if (c1 == c2) continue;
            if (ignoreCase) {
                char u1 = Character.toUpperCase(c1), u2 = Character.toUpperCase(c2);
                if (u1 == u2 || Character.toLowerCase(u1) == Character.toLowerCase(u2)) continue;
            }
            return false;
        }
        return true;
    }
    public boolean startsWith(String prefix, int toffset) {
        char[] pa = prefix.value;
        if (toffset < 0 || toffset > value.length - pa.length) return false;
        for (int i = 0; i < pa.length; i++) if (value[toffset + i] != pa[i]) return false;
        return true;
    }
    public boolean startsWith(String prefix) { return startsWith(prefix, 0); }
    public boolean endsWith(String suffix) { return startsWith(suffix, value.length - suffix.value.length); }

    public int hashCode() {
        int h = hash;
        if (h == 0 && value.length > 0) {
            char[] v = value;
            for (int i = 0; i < v.length; i++) h = 31 * h + v[i];
            hash = h;
        }
        return h;
    }

    public int indexOf(int ch) { return indexOf(ch, 0); }
    public int indexOf(int ch, int fromIndex) {
        char[] v = value;
        if (fromIndex < 0) fromIndex = 0;
        if (ch < Character.MIN_SUPPLEMENTARY_CODE_POINT) {
            for (int i = fromIndex; i < v.length; i++) if (v[i] == ch) return i;
            return -1;
        }
        return indexOf(new String(Character.toChars(ch)), fromIndex);
    }
    public int lastIndexOf(int ch) { return lastIndexOf(ch, value.length - 1); }
    public int lastIndexOf(int ch, int fromIndex) {
        char[] v = value;
        int i = Math.min(fromIndex, v.length - 1);
        for (; i >= 0; i--) if (v[i] == ch) return i;
        return -1;
    }
    public int indexOf(String str) { return indexOf(str, 0); }
    public int indexOf(String str, int fromIndex) {
        char[] v = value, t = str.value;
        int n = v.length, m = t.length;
        if (fromIndex < 0) fromIndex = 0;
        if (m == 0) return fromIndex <= n ? fromIndex : n;
        char first = t[0];
        int max = n - m;
        for (int i = fromIndex; i <= max; i++) {
            if (v[i] != first) {
                while (++i <= max && v[i] != first);
            }
            if (i <= max) {
                int j = i + 1, end = j + m - 1;
                for (int k = 1; j < end && v[j] == t[k]; j++, k++);
                if (j == end) return i;
            }
        }
        return -1;
    }
    public int lastIndexOf(String str) { return lastIndexOf(str, value.length); }
    public int lastIndexOf(String str, int fromIndex) {
        int m = str.value.length;
        int i = Math.min(fromIndex, value.length - m);
        for (; i >= 0; i--) if (startsWith(str, i)) return i;
        return -1;
    }

    public String substring(int beginIndex) { return substring(beginIndex, value.length); }
    public String substring(int beginIndex, int endIndex) {
        if (beginIndex < 0 || endIndex > value.length || beginIndex > endIndex)
            throw new StringIndexOutOfBoundsException("begin " + beginIndex + ", end " + endIndex + ", length " + value.length);
        if (beginIndex == 0 && endIndex == value.length) return this;
        int n = endIndex - beginIndex;
        char[] r = new char[n];
        System.arraycopy(value, beginIndex, r, 0, n);
        return new String(r, true);
    }
    public CharSequence subSequence(int beginIndex, int endIndex) { return substring(beginIndex, endIndex); }
    public String concat(String str) {
        if (str.isEmpty()) return this;
        char[] r = new char[value.length + str.value.length];
        System.arraycopy(value, 0, r, 0, value.length);
        System.arraycopy(str.value, 0, r, value.length, str.value.length);
        return new String(r, true);
    }
    public String replace(char oldChar, char newChar) {
        if (oldChar == newChar) return this;
        int i = indexOf(oldChar);
        if (i < 0) return this;
        char[] r = value.clone();
        for (; i < r.length; i++) if (r[i] == oldChar) r[i] = newChar;
        return new String(r, true);
    }
    public String replace(CharSequence target, CharSequence replacement) {
        String t = target.toString(), rep = replacement.toString();
        int i = indexOf(t);
        if (i < 0) return this;
        StringBuilder sb = new StringBuilder(value.length + 16);
        int last = 0;
        if (t.isEmpty()) {
            for (int k = 0; k < value.length; k++) sb.append(rep).append(value[k]);
            return sb.append(rep).toString();
        }
        while (i >= 0) {
            sb.append(value, last, i - last).append(rep);
            last = i + t.length();
            i = indexOf(t, last);
        }
        sb.append(value, last, value.length - last);
        return sb.toString();
    }
    public boolean contains(CharSequence s) { return indexOf(s.toString()) >= 0; }
    public boolean matches(String regex) { return Pattern.matches(regex, this); }
    public String replaceFirst(String regex, String replacement) {
        return Pattern.compile(regex).matcher(this).replaceFirst(replacement);
    }
    public String replaceAll(String regex, String replacement) {
        return Pattern.compile(regex).matcher(this).replaceAll(replacement);
    }
    public String[] split(String regex) { return split(regex, 0); }
    public String[] split(String regex, int limit) {
        /* fast path for single literal characters */
        char ch = 0;
        if (((regex.value.length == 1 && ".$|()[{^?*+\\".indexOf(ch = regex.charAt(0)) == -1) ||
             (regex.length() == 2 && regex.charAt(0) == '\\' && ((ch = regex.charAt(1)) - '0' | '9' - ch) < 0
              && (ch - 'a' | 'z' - ch) < 0 && (ch - 'A' | 'Z' - ch) < 0))) {
            int off = 0, next;
            boolean limited = limit > 0;
            ArrayList<String> list = new ArrayList<>();
            while ((next = indexOf(ch, off)) != -1) {
                if (!limited || list.size() < limit - 1) {
                    list.add(substring(off, next));
                    off = next + 1;
                } else {
                    break;
                }
            }
            if (off == 0) return new String[] {this};
            if (!limited || list.size() < limit) list.add(substring(off, value.length));
            int resultSize = list.size();
            if (limit == 0) while (resultSize > 0 && list.get(resultSize - 1).isEmpty()) resultSize--;
            String[] result = new String[resultSize];
            return list.subList(0, resultSize).toArray(result);
        }
        return Pattern.compile(regex).split(this, limit);
    }
    public static String join(CharSequence delimiter, CharSequence... elements) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < elements.length; i++) {
            if (i > 0) sb.append(delimiter);
            sb.append(elements[i]);
        }
        return sb.toString();
    }
    public static String join(CharSequence delimiter, Iterable<? extends CharSequence> elements) {
        StringBuilder sb = new StringBuilder();
        boolean first = true;
        for (CharSequence cs : elements) {
            if (!first) sb.append(delimiter);
            sb.append(cs);
            first = false;
        }
        return sb.toString();
    }
    public String toLowerCase(Locale locale) { return toLowerCase(); }
    public String toLowerCase() {
        char[] r = null;
        for (int i = 0; i < value.length; i++) {
            char c = value[i], l = Character.toLowerCase(c);
            if (c != l) {
                if (r == null) r = value.clone();
                r[i] = l;
            }
        }
        return r == null ? this : new String(r, true);
    }
    public String toUpperCase(Locale locale) { return toUpperCase(); }
    public String toUpperCase() {
        char[] r = null;
        for (int i = 0; i < value.length; i++) {
            char c = value[i], u = Character.toUpperCase(c);
            if (c != u) {
                if (r == null) r = value.clone();
                r[i] = u;
            }
        }
        return r == null ? this : new String(r, true);
    }
    public String trim() {
        int len = value.length, st = 0;
        while (st < len && value[st] <= ' ') st++;
        while (st < len && value[len - 1] <= ' ') len--;
        return (st > 0 || len < value.length) ? substring(st, len) : this;
    }
    public String strip() { return stripLeading().stripTrailing(); }
    public String stripLeading() {
        int st = 0;
        while (st < value.length && Character.isWhitespace(value[st])) st++;
        return substring(st);
    }
    public String stripTrailing() {
        int len = value.length;
        while (len > 0 && Character.isWhitespace(value[len - 1])) len--;
        return substring(0, len);
    }
    public boolean isBlank() {
        for (char c : value) if (!Character.isWhitespace(c)) return false;
        return true;
    }
    public Stream<String> lines() {
        List<String> l = new ArrayList<>();
        int start = 0;
        for (int i = 0; i < value.length; i++) {
            char c = value[i];
            if (c == '\n' || c == '\r') {
                l.add(substring(start, i));
                if (c == '\r' && i + 1 < value.length && value[i + 1] == '\n') i++;
                start = i + 1;
            }
        }
        if (start < value.length) l.add(substring(start));
        return l.stream();
    }
    public String indent(int n) {
        StringBuilder sb = new StringBuilder();
        Iterator<String> it = lines().iterator();
        while (it.hasNext()) {
            String line = it.next();
            if (n > 0) sb.append(" ".repeat(n)).append(line);
            else {
                int k = 0;
                while (k < -n && k < line.length() && Character.isWhitespace(line.charAt(k))) k++;
                sb.append(line.substring(k));
            }
            sb.append('\n');
        }
        return sb.toString();
    }
    public String stripIndent() { return this; }
    public String translateEscapes() { return this; }
    public String repeat(int count) {
        if (count < 0) throw new IllegalArgumentException("count is negative: " + count);
        if (count == 1) return this;
        int n = value.length;
        if (n == 0 || count == 0) return "";
        char[] r = new char[n * count];
        for (int i = 0; i < count; i++) System.arraycopy(value, 0, r, i * n, n);
        return new String(r, true);
    }
    public String toString() { return this; }
    public char[] toCharArray() { return value.clone(); }
    public String formatted(Object... args) { return format(this, args); }
    public static String format(String format, Object... args) { return new Formatter().format(format, args).toString(); }
    public static String format(Locale l, String format, Object... args) { return format(format, args); }
    public static String valueOf(Object obj) { return (obj == null) ? "null" : obj.toString(); }
    public static String valueOf(char[] data) { return new String(data); }
    public static String valueOf(char[] data, int offset, int count) { return new String(data, offset, count); }
    public static String copyValueOf(char[] data, int offset, int count) { return new String(data, offset, count); }
    public static String copyValueOf(char[] data) { return new String(data); }
    public static String valueOf(boolean b) { return b ? "true" : "false"; }
    public static String valueOf(char c) { return new String(new char[] {c}, true); }
    public static String valueOf(int i) { return Integer.toString(i); }
    public static String valueOf(long l) { return Long.toString(l); }
    public static String valueOf(float f) { return Float.toString(f); }
    public static String valueOf(double d) { return Double.toString(d); }
    public native String intern();
    public java.util.stream.IntStream codePoints() {
        int[] cps = new int[codePointCount(0, value.length)];
        for (int i = 0, k = 0; i < value.length; k++) {
            int cp = codePointAt(i);
            cps[k] = cp;
            i += Character.charCount(cp);
        }
        return java.util.stream.IntStream.of(cps);
    }
    public java.util.stream.IntStream chars() {
        int[] a = new int[value.length];
        for (int i = 0; i < a.length; i++) a[i] = value[i];
        return java.util.stream.IntStream.of(a);
    }
    public int offsetByCodePoints(int index, int codePointOffset) {
        int i = index;
        for (int k = 0; k < codePointOffset; k++) i += Character.charCount(codePointAt(i));
        return i;
    }
}
