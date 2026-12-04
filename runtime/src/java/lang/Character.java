package java.lang;

public final class Character implements java.io.Serializable, Comparable<Character> {
    public static final int MIN_RADIX = 2;
    public static final int MAX_RADIX = 36;
    public static final char MIN_VALUE = '\u0000';
    public static final char MAX_VALUE = '￿';
    public static final char MIN_HIGH_SURROGATE = '\uD800';
    public static final char MAX_HIGH_SURROGATE = '\uDBFF';
    public static final char MIN_LOW_SURROGATE = '\uDC00';
    public static final char MAX_LOW_SURROGATE = '\uDFFF';
    public static final char MIN_SURROGATE = MIN_HIGH_SURROGATE;
    public static final char MAX_SURROGATE = MAX_LOW_SURROGATE;
    public static final int MIN_SUPPLEMENTARY_CODE_POINT = 0x010000;
    public static final int MIN_CODE_POINT = 0;
    public static final int MAX_CODE_POINT = 0X10FFFF;
    public static final int SIZE = 16;
    public static final int BYTES = 2;
    @SuppressWarnings("unchecked")
    public static final Class<Character> TYPE = (Class<Character>) Class.getPrimitiveClass("char");
    private static final Character[] cache = new Character[128];

    private final char value;

    @Deprecated public Character(char value) { this.value = value; }
    public static Character valueOf(char c) {
        if (c < 128) {
            Character x = cache[c];
            if (x == null) cache[c] = x = new Character(c);
            return x;
        }
        return new Character(c);
    }
    public char charValue() { return value; }
    public int hashCode() { return value; }
    public static int hashCode(char value) { return value; }
    public boolean equals(Object obj) { return obj instanceof Character && value == ((Character) obj).charValue(); }
    public String toString() { return String.valueOf(value); }
    public static String toString(char c) { return String.valueOf(c); }
    public static String toString(int codePoint) { return new String(toChars(codePoint)); }
    public int compareTo(Character o) { return value - o.value; }
    public static int compare(char x, char y) { return x - y; }

    public static boolean isLowerCase(char ch) { return isLowerCase((int) ch); }
    public static boolean isLowerCase(int ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= 0xDF && ch <= 0xFF && ch != 0xF7) || ch == 0xB5 || ch == 0xAA || ch == 0xBA;
    }
    public static boolean isUpperCase(char ch) { return isUpperCase((int) ch); }
    public static boolean isUpperCase(int ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 0xC0 && ch <= 0xDE && ch != 0xD7);
    }
    public static boolean isTitleCase(char ch) { return false; }
    public static boolean isDigit(char ch) { return isDigit((int) ch); }
    public static boolean isDigit(int ch) { return ch >= '0' && ch <= '9'; }
    public static boolean isDefined(char ch) { return true; }
    public static boolean isLetter(char ch) { return isLetter((int) ch); }
    public static boolean isLetter(int ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= 0xC0 && ch != 0xD7 && ch != 0xF7 && ch <= 0x24F)
            || (ch >= 0x370 && ch <= 0x3FF) || (ch >= 0x400 && ch <= 0x4FF) || ch == 0xAA || ch == 0xB5 || ch == 0xBA
            || (ch >= 0x4E00 && ch <= 0x9FFF);
    }
    public static boolean isLetterOrDigit(char ch) { return isLetter(ch) || isDigit(ch); }
    public static boolean isLetterOrDigit(int ch) { return isLetter(ch) || isDigit(ch); }
    public static boolean isAlphabetic(int ch) { return isLetter(ch); }
    public static boolean isJavaIdentifierStart(char ch) { return isLetter(ch) || ch == '_' || ch == '$'; }
    public static boolean isJavaIdentifierStart(int ch) { return isLetter(ch) || ch == '_' || ch == '$'; }
    public static boolean isJavaIdentifierPart(char ch) { return isLetterOrDigit(ch) || ch == '_' || ch == '$'; }
    public static boolean isJavaIdentifierPart(int ch) { return isLetterOrDigit(ch) || ch == '_' || ch == '$'; }
    public static boolean isUnicodeIdentifierStart(char ch) { return isLetter(ch); }
    public static boolean isUnicodeIdentifierPart(char ch) { return isLetterOrDigit(ch) || ch == '_'; }
    public static boolean isIdentifierIgnorable(char ch) { return (ch >= 0 && ch <= 8) || (ch >= 0xE && ch <= 0x1B) || (ch >= 0x7F && ch <= 0x9F); }
    public static boolean isSpaceChar(char ch) { return ch == ' ' || ch == 0xA0 || ch == 0x2028 || ch == 0x2029 || (ch >= 0x2000 && ch <= 0x200A) || ch == 0x3000; }
    public static boolean isWhitespace(char ch) { return isWhitespace((int) ch); }
    public static boolean isWhitespace(int ch) {
        return ch == ' ' || (ch >= 0x09 && ch <= 0x0D) || (ch >= 0x1C && ch <= 0x1F) || ch == 0x2028 || ch == 0x2029
            || (ch >= 0x2000 && ch <= 0x2006) || (ch >= 0x2008 && ch <= 0x200A) || ch == 0x3000 || ch == 0x1680 || ch == 0x205F;
    }
    public static boolean isISOControl(char ch) { return ch <= 0x1F || (ch >= 0x7F && ch <= 0x9F); }
    public static boolean isISOControl(int ch) { return (ch >= 0 && ch <= 0x1F) || (ch >= 0x7F && ch <= 0x9F); }

    public static char toLowerCase(char ch) { return (char) toLowerCase((int) ch); }
    public static int toLowerCase(int ch) {
        if (ch >= 'A' && ch <= 'Z') return ch + 32;
        if (ch >= 0xC0 && ch <= 0xDE && ch != 0xD7) return ch + 32;
        if (ch >= 0x391 && ch <= 0x3A9) return ch + 32;
        if (ch >= 0x410 && ch <= 0x42F) return ch + 32;
        return ch;
    }
    public static char toUpperCase(char ch) { return (char) toUpperCase((int) ch); }
    public static int toUpperCase(int ch) {
        if (ch >= 'a' && ch <= 'z') return ch - 32;
        if (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7) return ch - 32;
        if (ch >= 0x3B1 && ch <= 0x3C9 && ch != 0x3C2) return ch - 32;
        if (ch >= 0x430 && ch <= 0x44F) return ch - 32;
        return ch;
    }
    public static char toTitleCase(char ch) { return toUpperCase(ch); }

    public static int digit(char ch, int radix) { return digit((int) ch, radix); }
    public static int digit(int ch, int radix) {
        int v;
        if (ch >= '0' && ch <= '9') v = ch - '0';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'Z') v = ch - 'A' + 10;
        else return -1;
        return v < radix ? v : -1;
    }
    public static int getNumericValue(char ch) {
        int d = digit(ch, 36);
        return d;
    }
    public static char forDigit(int digit, int radix) {
        if (digit >= radix || digit < 0 || radix < MIN_RADIX || radix > MAX_RADIX) return '\0';
        return digit < 10 ? (char) ('0' + digit) : (char) ('a' - 10 + digit);
    }

    public static boolean isHighSurrogate(char ch) { return ch >= MIN_HIGH_SURROGATE && ch <= MAX_HIGH_SURROGATE; }
    public static boolean isLowSurrogate(char ch) { return ch >= MIN_LOW_SURROGATE && ch <= MAX_LOW_SURROGATE; }
    public static boolean isSurrogate(char ch) { return ch >= MIN_SURROGATE && ch <= MAX_SURROGATE; }
    public static boolean isSurrogatePair(char high, char low) { return isHighSurrogate(high) && isLowSurrogate(low); }
    public static boolean isValidCodePoint(int cp) { return cp >= 0 && cp <= MAX_CODE_POINT; }
    public static boolean isBmpCodePoint(int cp) { return cp >>> 16 == 0; }
    public static boolean isSupplementaryCodePoint(int cp) { return cp >= MIN_SUPPLEMENTARY_CODE_POINT && cp <= MAX_CODE_POINT; }
    public static int charCount(int codePoint) { return codePoint >= MIN_SUPPLEMENTARY_CODE_POINT ? 2 : 1; }
    public static int toCodePoint(char high, char low) { return ((high << 10) + low) + (MIN_SUPPLEMENTARY_CODE_POINT - (MIN_HIGH_SURROGATE << 10) - MIN_LOW_SURROGATE); }
    public static char highSurrogate(int codePoint) { return (char) ((codePoint >>> 10) + (MIN_HIGH_SURROGATE - (MIN_SUPPLEMENTARY_CODE_POINT >>> 10))); }
    public static char lowSurrogate(int codePoint) { return (char) ((codePoint & 0x3ff) + MIN_LOW_SURROGATE); }
    public static char[] toChars(int codePoint) {
        if (isBmpCodePoint(codePoint)) return new char[] {(char) codePoint};
        return new char[] {highSurrogate(codePoint), lowSurrogate(codePoint)};
    }
    public static int codePointAt(CharSequence seq, int index) {
        char c1 = seq.charAt(index);
        if (isHighSurrogate(c1) && ++index < seq.length()) {
            char c2 = seq.charAt(index);
            if (isLowSurrogate(c2)) return toCodePoint(c1, c2);
        }
        return c1;
    }
    public static int codePointAt(char[] a, int index) {
        char c1 = a[index];
        if (isHighSurrogate(c1) && ++index < a.length) {
            char c2 = a[index];
            if (isLowSurrogate(c2)) return toCodePoint(c1, c2);
        }
        return c1;
    }
    public static char reverseBytes(char ch) { return (char) (((ch & 0xFF00) >> 8) | (ch << 8)); }
    public static int getType(char ch) {
        if (isUpperCase(ch)) return 1;
        if (isLowerCase(ch)) return 2;
        if (isDigit(ch)) return 9;
        if (isSpaceChar(ch)) return 12;
        return 0;
    }
}
