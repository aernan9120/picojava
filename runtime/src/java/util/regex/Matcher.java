package java.util.regex;

import java.util.ArrayList;
import java.util.List;
import java.util.function.Function;
import java.util.stream.Stream;

public final class Matcher implements MatchResult {
    static final int NOANCHOR = 0, ENDANCHOR = 1;

    private Pattern pattern;
    private CharSequence text;
    int from, to;
    int[] groups;
    int[] starts;
    int[] loopCount, loopPos;
    int acceptMode;
    int last;
    int lookEnd;
    int lookBehindTarget;
    private int searchFrom;
    private boolean matched;
    private int appendPos;

    Matcher(Pattern p, CharSequence text) {
        this.pattern = p;
        this.text = text;
        groups = new int[(p.groupCount + 1) * 2];
        starts = new int[p.groupCount + 1];
        loopCount = new int[Math.max(1, p.loopCount)];
        loopPos = new int[Math.max(1, p.loopCount)];
        reset();
    }
    public Pattern pattern() { return pattern; }
    public Matcher usePattern(Pattern newPattern) {
        int sf = searchFrom;
        Matcher m = new Matcher(newPattern, text);
        this.pattern = newPattern;
        this.groups = m.groups;
        this.starts = m.starts;
        this.loopCount = m.loopCount;
        this.loopPos = m.loopPos;
        searchFrom = sf;
        return this;
    }
    public Matcher reset() {
        from = 0;
        to = text.length();
        searchFrom = 0;
        matched = false;
        appendPos = 0;
        clearGroups();
        return this;
    }
    public Matcher reset(CharSequence input) {
        text = input;
        return reset();
    }
    public Matcher region(int start, int end) {
        reset();
        from = start;
        to = end;
        searchFrom = start;
        return this;
    }
    public int regionStart() { return from; }
    public int regionEnd() { return to; }
    private void clearGroups() { for (int i = 0; i < groups.length; i++) groups[i] = -1; }

    private boolean matchAt(int i, int mode) {
        clearGroups();
        acceptMode = mode;
        groups[0] = i;
        boolean r = pattern.root.match(this, i, text);
        if (r) {
            groups[0] = i;
            groups[1] = last;
        }
        matched = r;
        return r;
    }
    public boolean matches() {
        boolean r = matchAt(from, ENDANCHOR);
        if (r) searchFrom = groups[1];
        return r;
    }
    public boolean lookingAt() {
        boolean r = matchAt(from, NOANCHOR);
        if (r) searchFrom = groups[1];
        return r;
    }
    public boolean find() {
        int start = searchFrom;
        if (start > to) { matched = false; return false; }
        for (int i = start; i <= to; i++) {
            if (matchAt(i, NOANCHOR)) {
                searchFrom = groups[1] == groups[0] ? groups[1] + 1 : groups[1];
                return true;
            }
        }
        searchFrom = to + 1;
        matched = false;
        return false;
    }
    public boolean find(int start) {
        if (start < 0 || start > text.length()) throw new IndexOutOfBoundsException("Illegal start index");
        reset();
        searchFrom = start;
        return find();
    }
    private void check() { if (!matched) throw new IllegalStateException("No match found"); }
    public int start() { check(); return groups[0]; }
    public int start(int group) { check(); if (group > groupCount()) throw new IndexOutOfBoundsException("No group " + group); return groups[group * 2]; }
    public int start(String name) { return start(groupIndex(name)); }
    public int end() { check(); return groups[1]; }
    public int end(int group) { check(); if (group > groupCount()) throw new IndexOutOfBoundsException("No group " + group); return groups[group * 2 + 1]; }
    public int end(String name) { return end(groupIndex(name)); }
    public String group() { return group(0); }
    public String group(int group) {
        check();
        if (group < 0 || group > groupCount()) throw new IndexOutOfBoundsException("No group " + group);
        int s = groups[group * 2], e = groups[group * 2 + 1];
        if (s < 0 || e < 0) return null;
        return text.subSequence(s, e).toString();
    }
    public String group(String name) { return group(groupIndex(name)); }
    private int groupIndex(String name) {
        Integer g = pattern.namedGroups.get(name);
        if (g == null) throw new IllegalArgumentException("No group with name <" + name + ">");
        return g;
    }
    public int groupCount() { return pattern.groupCount; }
    public boolean hitEnd() { return searchFrom >= to; }
    public MatchResult toMatchResult() {
        check();
        final int[] g = groups.clone();
        final String t = text.toString();
        final int gc = groupCount();
        return new MatchResult() {
            public int start() { return g[0]; }
            public int start(int group) { return g[group * 2]; }
            public int end() { return g[1]; }
            public int end(int group) { return g[group * 2 + 1]; }
            public String group() { return group(0); }
            public String group(int group) { return g[group * 2] < 0 ? null : t.substring(g[group * 2], g[group * 2 + 1]); }
            public int groupCount() { return gc; }
        };
    }
    public Stream<MatchResult> results() {
        List<MatchResult> l = new ArrayList<>();
        reset();
        while (find()) l.add(toMatchResult());
        return l.stream();
    }

    private String expand(String replacement) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < replacement.length(); i++) {
            char c = replacement.charAt(i);
            if (c == '\\') {
                i++;
                if (i >= replacement.length()) throw new IllegalArgumentException("character to be escaped is missing");
                sb.append(replacement.charAt(i));
            } else if (c == '$') {
                i++;
                if (i >= replacement.length()) throw new IllegalArgumentException("Illegal group reference: group index is missing");
                if (replacement.charAt(i) == '{') {
                    int end = replacement.indexOf('}', i);
                    String name = replacement.substring(i + 1, end);
                    String g = group(name);
                    if (g != null) sb.append(g);
                    i = end;
                } else {
                    int g = replacement.charAt(i) - '0';
                    if (g < 0 || g > 9) throw new IllegalArgumentException("Illegal group reference");
                    while (i + 1 < replacement.length() && Character.isDigit(replacement.charAt(i + 1))) {
                        int ng = g * 10 + (replacement.charAt(i + 1) - '0');
                        if (ng > groupCount()) break;
                        g = ng;
                        i++;
                    }
                    String gs = group(g);
                    if (gs != null) sb.append(gs);
                }
            } else sb.append(c);
        }
        return sb.toString();
    }
    public Matcher appendReplacement(StringBuilder sb, String replacement) {
        check();
        sb.append(text, appendPos, start()).append(expand(replacement));
        appendPos = end();
        return this;
    }
    public Matcher appendReplacement(StringBuffer sb, String replacement) {
        check();
        sb.append(text, appendPos, start()).append(expand(replacement));
        appendPos = end();
        return this;
    }
    public StringBuilder appendTail(StringBuilder sb) { return sb.append(text, appendPos, text.length()); }
    public StringBuffer appendTail(StringBuffer sb) { return sb.append(text, appendPos, text.length()); }
    public String replaceAll(String replacement) {
        reset();
        if (!find()) return text.toString();
        StringBuilder sb = new StringBuilder();
        do appendReplacement(sb, replacement); while (find());
        return appendTail(sb).toString();
    }
    public String replaceAll(Function<MatchResult, String> replacer) {
        reset();
        if (!find()) return text.toString();
        StringBuilder sb = new StringBuilder();
        do {
            String r = replacer.apply(this);
            sb.append(text, appendPos, start()).append(r);
            appendPos = end();
        } while (find());
        return appendTail(sb).toString();
    }
    public String replaceFirst(String replacement) {
        reset();
        if (!find()) return text.toString();
        StringBuilder sb = new StringBuilder();
        appendReplacement(sb, replacement);
        return appendTail(sb).toString();
    }
    public static String quoteReplacement(String s) {
        if ((s.indexOf('\\') == -1) && (s.indexOf('$') == -1)) return s;
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == '\\' || c == '$') sb.append('\\');
            sb.append(c);
        }
        return sb.toString();
    }
    public String toString() { return "java.util.regex.Matcher[pattern=" + pattern + " region=" + from + "," + to + " lastmatch=" + (matched ? group() : "") + "]"; }
}
