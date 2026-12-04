package java.lang;

/* String.CASE_INSENSITIVE_ORDER; a separate class so String's static init stays small. */
final class CaseInsensitive implements java.util.Comparator<String>, java.io.Serializable {
    static final CaseInsensitive INSTANCE = new CaseInsensitive();
    private CaseInsensitive() {}
    public int compare(String a, String b) { return a.compareToIgnoreCase(b); }
}
