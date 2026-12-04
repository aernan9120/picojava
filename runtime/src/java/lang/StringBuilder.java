package java.lang;

public final class StringBuilder extends AbstractStringBuilder implements java.io.Serializable, Comparable<StringBuilder> {
    public StringBuilder() { super(16); }
    public StringBuilder(int capacity) { super(capacity); }
    public StringBuilder(String str) { super(str.length() + 16); appendStr(str); }
    public StringBuilder(CharSequence seq) { super(seq.length() + 16); appendCs(seq); }

    public StringBuilder append(Object obj) { appendObj(obj); return this; }
    public StringBuilder append(String str) { appendStr(str); return this; }
    public StringBuilder append(StringBuffer sb) { appendStr(sb == null ? null : sb.toString()); return this; }
    public StringBuilder append(CharSequence s) { appendCs(s); return this; }
    public StringBuilder append(CharSequence s, int start, int end) { appendCs(s, start, end); return this; }
    public StringBuilder append(char[] str) { appendChars(str, 0, str.length); return this; }
    public StringBuilder append(char[] str, int offset, int len) { appendChars(str, offset, len); return this; }
    public StringBuilder append(boolean b) { appendStr(b ? "true" : "false"); return this; }
    public StringBuilder append(char c) { appendChar(c); return this; }
    public StringBuilder append(int i) { appendInt(i); return this; }
    public StringBuilder append(long lng) { appendStr(Long.toString(lng)); return this; }
    public StringBuilder append(float f) { appendStr(Float.toString(f)); return this; }
    public StringBuilder append(double d) { appendStr(Double.toString(d)); return this; }
    public StringBuilder appendCodePoint(int codePoint) { appendCodePoint0(codePoint); return this; }
    public StringBuilder delete(int start, int end) { delete0(start, end); return this; }
    public StringBuilder deleteCharAt(int index) { deleteCharAt0(index); return this; }
    public StringBuilder replace(int start, int end, String str) { replace0(start, end, str); return this; }
    public StringBuilder insert(int offset, Object obj) { insert0(offset, String.valueOf(obj)); return this; }
    public StringBuilder insert(int offset, String str) { insert0(offset, str); return this; }
    public StringBuilder insert(int offset, char[] str) { insert0(offset, new String(str)); return this; }
    public StringBuilder insert(int index, char[] str, int offset, int len) { insert0(index, new String(str, offset, len)); return this; }
    public StringBuilder insert(int dstOffset, CharSequence s) { insert0(dstOffset, String.valueOf(s)); return this; }
    public StringBuilder insert(int offset, boolean b) { insert0(offset, String.valueOf(b)); return this; }
    public StringBuilder insert(int offset, char c) { insert0(offset, String.valueOf(c)); return this; }
    public StringBuilder insert(int offset, int i) { insert0(offset, String.valueOf(i)); return this; }
    public StringBuilder insert(int offset, long l) { insert0(offset, String.valueOf(l)); return this; }
    public StringBuilder insert(int offset, float f) { insert0(offset, String.valueOf(f)); return this; }
    public StringBuilder insert(int offset, double d) { insert0(offset, String.valueOf(d)); return this; }
    public StringBuilder reverse() { reverse0(); return this; }
    public int compareTo(StringBuilder another) { return compareTo0(another); }
    public String toString() { return new String(value, 0, count); }
}
