package java.util;

public final class Locale {
    public static final Locale ROOT = new Locale("", "");
    public static final Locale ENGLISH = new Locale("en", "");
    public static final Locale US = new Locale("en", "US");
    public static final Locale UK = new Locale("en", "GB");
    private final String language, country;
    public Locale(String language) { this(language, ""); }
    public Locale(String language, String country) { this.language = language; this.country = country; }
    public static Locale getDefault() { return US; }
    public static void setDefault(Locale l) {}
    public String getLanguage() { return language; }
    public String getCountry() { return country; }
    public String toString() { return country.isEmpty() ? language : language + "_" + country; }
    public static Locale of(String language) { return new Locale(language); }
    public static Locale of(String language, String country) { return new Locale(language, country); }
}
