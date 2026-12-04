package java.lang;

public final class StringBuffer extends AbstractStringBuilder implements java.io.Serializable, Comparable<StringBuffer> {
    public StringBuffer() { super(16); }
    public StringBuffer(int capacity) { super(capacity); }
    public StringBuffer(String str) { super(str.length() + 16); appendStr(str); }
    public StringBuffer(CharSequence seq) { super(seq.length() + 16); appendCs(seq); }

    public synchronized int length() { return count; }
    public synchronized char charAt(int index) { return super.charAt(index); }
    public synchronized void setCharAt(int index, char ch) { super.setCharAt(index, ch); }
    public synchronized void setLength(int n) { super.setLength(n); }
    public synchronized StringBuffer append(Object obj) { appendObj(obj); return this; }
    public synchronized StringBuffer append(String str) { appendStr(str); return this; }
    public synchronized StringBuffer append(StringBuffer sb) { appendStr(sb == null ? null : sb.toString()); return this; }
    public synchronized StringBuffer append(CharSequence s) { appendCs(s); return this; }
    public synchronized StringBuffer append(CharSequence s, int start, int end) { appendCs(s, start, end); return this; }
    public synchronized StringBuffer append(char[] str) { appendChars(str, 0, str.length); return this; }
    public synchronized StringBuffer append(char[] str, int offset, int len) { appendChars(str, offset, len); return this; }
    public synchronized StringBuffer append(boolean b) { appendStr(b ? "true" : "false"); return this; }
    public synchronized StringBuffer append(char c) { appendChar(c); return this; }
    public synchronized StringBuffer append(int i) { appendInt(i); return this; }
    public synchronized StringBuffer append(long lng) { appendStr(Long.toString(lng)); return this; }
    public synchronized StringBuffer append(float f) { appendStr(Float.toString(f)); return this; }
    public synchronized StringBuffer append(double d) { appendStr(Double.toString(d)); return this; }
    public synchronized StringBuffer appendCodePoint(int codePoint) { appendCodePoint0(codePoint); return this; }
    public synchronized StringBuffer delete(int start, int end) { delete0(start, end); return this; }
    public synchronized StringBuffer deleteCharAt(int index) { deleteCharAt0(index); return this; }
    public synchronized StringBuffer replace(int start, int end, String str) { replace0(start, end, str); return this; }
    public synchronized StringBuffer insert(int offset, Object obj) { insert0(offset, String.valueOf(obj)); return this; }
    public synchronized StringBuffer insert(int offset, String str) { insert0(offset, str); return this; }
    public synchronized StringBuffer insert(int offset, char[] str) { insert0(offset, new String(str)); return this; }
    public synchronized StringBuffer insert(int offset, boolean b) { insert0(offset, String.valueOf(b)); return this; }
    public synchronized StringBuffer insert(int offset, char c) { insert0(offset, String.valueOf(c)); return this; }
    public synchronized StringBuffer insert(int offset, int i) { insert0(offset, String.valueOf(i)); return this; }
    public synchronized StringBuffer insert(int offset, long l) { insert0(offset, String.valueOf(l)); return this; }
    public synchronized StringBuffer insert(int offset, double d) { insert0(offset, String.valueOf(d)); return this; }
    public synchronized StringBuffer reverse() { reverse0(); return this; }
    public synchronized String substring(int start, int end) { return super.substring(start, end); }
    public synchronized int compareTo(StringBuffer another) { return compareTo0(another); }
    public synchronized String toString() { return new String(value, 0, count); }
}
