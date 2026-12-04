package java.lang;

abstract class AbstractStringBuilder implements Appendable, CharSequence {
    char[] value;
    int count;

    AbstractStringBuilder(int capacity) { value = new char[capacity]; }

    public int length() { return count; }
    public int capacity() { return value.length; }
    public void ensureCapacity(int minimumCapacity) { if (minimumCapacity > value.length) grow(minimumCapacity); }
    private void grow(int min) {
        int n = value.length * 2 + 2;
        if (n < min) n = min;
        char[] nv = new char[n];
        System.arraycopy(value, 0, nv, 0, count);
        value = nv;
    }
    public void trimToSize() {
        if (count < value.length) {
            char[] nv = new char[count];
            System.arraycopy(value, 0, nv, 0, count);
            value = nv;
        }
    }
    public void setLength(int newLength) {
        if (newLength < 0) throw new StringIndexOutOfBoundsException(newLength);
        ensureCapacity(newLength);
        for (int i = count; i < newLength; i++) value[i] = '\0';
        count = newLength;
    }
    public char charAt(int index) {
        if (index < 0 || index >= count) throw new StringIndexOutOfBoundsException("index " + index + ",length " + count);
        return value[index];
    }
    public int codePointAt(int index) { return Character.codePointAt(value, index); }
    public void getChars(int srcBegin, int srcEnd, char[] dst, int dstBegin) {
        if (srcBegin < 0 || srcEnd > count || srcBegin > srcEnd) throw new StringIndexOutOfBoundsException();
        System.arraycopy(value, srcBegin, dst, dstBegin, srcEnd - srcBegin);
    }
    public void setCharAt(int index, char ch) {
        if (index < 0 || index >= count) throw new StringIndexOutOfBoundsException("index " + index + ",length " + count);
        value[index] = ch;
    }
    AbstractStringBuilder appendObj(Object obj) { return appendStr(String.valueOf(obj)); }
    AbstractStringBuilder appendStr(String str) {
        if (str == null) str = "null";
        int len = str.length();
        if (count + len > value.length) grow(count + len);
        str.getChars(0, len, value, count);
        count += len;
        return this;
    }
    AbstractStringBuilder appendCs(CharSequence s) {
        if (s == null) return appendStr("null");
        if (s instanceof String) return appendStr((String) s);
        return appendCs(s, 0, s.length());
    }
    AbstractStringBuilder appendCs(CharSequence s, int start, int end) {
        if (s == null) s = "null";
        if (start < 0 || start > end || end > s.length()) throw new IndexOutOfBoundsException();
        int len = end - start;
        if (count + len > value.length) grow(count + len);
        for (int i = start; i < end; i++) value[count++] = s.charAt(i);
        return this;
    }
    AbstractStringBuilder appendChars(char[] str, int offset, int len) {
        if (count + len > value.length) grow(count + len);
        System.arraycopy(str, offset, value, count, len);
        count += len;
        return this;
    }
    AbstractStringBuilder appendChar(char c) {
        if (count == value.length) grow(count + 1);
        value[count++] = c;
        return this;
    }
    AbstractStringBuilder appendInt(int i) {
        if (i >= 0 && i < 10) return appendChar((char) ('0' + i));
        return appendStr(Integer.toString(i));
    }
    AbstractStringBuilder appendCodePoint0(int codePoint) {
        if (Character.isBmpCodePoint(codePoint)) return appendChar((char) codePoint);
        appendChar(Character.highSurrogate(codePoint));
        return appendChar(Character.lowSurrogate(codePoint));
    }
    AbstractStringBuilder delete0(int start, int end) {
        if (end > count) end = count;
        if (start < 0 || start > end) throw new StringIndexOutOfBoundsException("start " + start + ", end " + end + ", length " + count);
        int len = end - start;
        if (len > 0) {
            System.arraycopy(value, start + len, value, start, count - end);
            count -= len;
        }
        return this;
    }
    AbstractStringBuilder deleteCharAt0(int index) {
        if (index < 0 || index >= count) throw new StringIndexOutOfBoundsException("index " + index + ",length " + count);
        System.arraycopy(value, index + 1, value, index, count - index - 1);
        count--;
        return this;
    }
    AbstractStringBuilder replace0(int start, int end, String str) {
        if (start < 0 || start > count || start > end) throw new StringIndexOutOfBoundsException("start " + start + ", end " + end + ", length " + count);
        if (end > count) end = count;
        int len = str.length();
        int newCount = count + len - (end - start);
        ensureCapacity(newCount);
        System.arraycopy(value, end, value, start + len, count - end);
        str.getChars(0, len, value, start);
        count = newCount;
        return this;
    }
    AbstractStringBuilder insert0(int offset, String str) {
        if (offset < 0 || offset > count) throw new StringIndexOutOfBoundsException("offset " + offset + ", length " + count);
        if (str == null) str = "null";
        int len = str.length();
        ensureCapacity(count + len);
        System.arraycopy(value, offset, value, offset + len, count - offset);
        str.getChars(0, len, value, offset);
        count += len;
        return this;
    }
    AbstractStringBuilder reverse0() {
        int n = count - 1;
        for (int j = (n - 1) >> 1; j >= 0; j--) {
            int k = n - j;
            char cj = value[j];
            value[j] = value[k];
            value[k] = cj;
        }
        /* fix surrogate pairs */
        for (int i = 0; i < count - 1; i++) {
            char c2 = value[i];
            if (Character.isLowSurrogate(c2)) {
                char c1 = value[i + 1];
                if (Character.isHighSurrogate(c1)) {
                    value[i++] = c1;
                    value[i] = c2;
                }
            }
        }
        return this;
    }
    public String substring(int start) { return substring(start, count); }
    public String substring(int start, int end) {
        if (start < 0 || end > count || start > end) throw new StringIndexOutOfBoundsException("start " + start + ", end " + end + ", length " + count);
        return new String(value, start, end - start);
    }
    public CharSequence subSequence(int start, int end) { return substring(start, end); }
    public int indexOf(String str) { return indexOf(str, 0); }
    public int indexOf(String str, int fromIndex) { return toString().indexOf(str, fromIndex); }
    public int lastIndexOf(String str) { return lastIndexOf(str, count); }
    public int lastIndexOf(String str, int fromIndex) { return toString().lastIndexOf(str, fromIndex); }
    public int compareTo0(AbstractStringBuilder another) {
        int n = Math.min(count, another.count);
        for (int i = 0; i < n; i++) {
            int d = value[i] - another.value[i];
            if (d != 0) return d;
        }
        return count - another.count;
    }
    public abstract String toString();
}
