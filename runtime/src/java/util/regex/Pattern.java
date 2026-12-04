package java.util.regex;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.Predicate;
import java.util.stream.Stream;

/**
 * Backtracking regular expression engine supporting the commonly used
 * subset of java.util.regex: classes, shorthand classes, anchors, groups
 * (capturing, non-capturing, named), alternation, greedy/lazy/possessive
 * quantifiers, back references, look-ahead and look-behind, and the
 * CASE_INSENSITIVE, MULTILINE, DOTALL and LITERAL flags.
 */
public final class Pattern implements java.io.Serializable {
    public static final int UNIX_LINES = 0x01;
    public static final int CASE_INSENSITIVE = 0x02;
    public static final int COMMENTS = 0x04;
    public static final int MULTILINE = 0x08;
    public static final int LITERAL = 0x10;
    public static final int DOTALL = 0x20;
    public static final int UNICODE_CASE = 0x40;
    public static final int CANON_EQ = 0x80;
    public static final int UNICODE_CHARACTER_CLASS = 0x100;

    private final String pattern;
    private int flags;
    Node root;
    int groupCount;
    int loopCount;
    Map<String, Integer> namedGroups = new HashMap<>();

    /* parser state */
    private transient char[] src;
    private transient int pos;

    private Pattern(String p, int f) {
        pattern = p;
        flags = f;
        if ((f & LITERAL) != 0) {
            root = new Slice(p.toCharArray(), (f & CASE_INSENSITIVE) != 0);
            root.next = new Accept();
            return;
        }
        src = p.toCharArray();
        pos = 0;
        Node[] chain = parseAlternation(new Accept());
        if (pos < src.length) throw error("Unmatched closing ')'");
        root = chain[0];
        src = null;
    }

    public static Pattern compile(String regex) { return new Pattern(regex, 0); }
    public static Pattern compile(String regex, int flags) { return new Pattern(regex, flags); }
    public String pattern() { return pattern; }
    public String toString() { return pattern; }
    public int flags() { return flags; }
    public Matcher matcher(CharSequence input) { return new Matcher(this, input); }
    public static boolean matches(String regex, CharSequence input) { return compile(regex).matcher(input).matches(); }
    public Predicate<String> asPredicate() { return s -> matcher(s).find(); }
    public Predicate<String> asMatchPredicate() { return s -> matcher(s).matches(); }
    public static String quote(String s) {
        int slashEIndex = s.indexOf("\\E");
        if (slashEIndex == -1) return "\\Q" + s + "\\E";
        StringBuilder sb = new StringBuilder(s.length() * 2);
        sb.append("\\Q");
        int current = 0;
        while ((slashEIndex = s.indexOf("\\E", current)) != -1) {
            sb.append(s, current, slashEIndex);
            current = slashEIndex + 2;
            sb.append("\\E\\\\E\\Q");
        }
        sb.append(s, current, s.length());
        sb.append("\\E");
        return sb.toString();
    }
    public String[] split(CharSequence input) { return split(input, 0); }
    public String[] split(CharSequence input, int limit) {
        int index = 0;
        boolean matchLimited = limit > 0;
        ArrayList<String> matchList = new ArrayList<>();
        Matcher m = matcher(input);
        while (m.find()) {
            if (!matchLimited || matchList.size() < limit - 1) {
                if (index == 0 && index == m.start() && m.start() == m.end()) continue;
                matchList.add(input.subSequence(index, m.start()).toString());
                index = m.end();
            } else if (matchList.size() == limit - 1) {
                matchList.add(input.subSequence(index, input.length()).toString());
                index = m.end();
                break;
            }
        }
        if (index == 0) return new String[] {input.toString()};
        if (!matchLimited || matchList.size() < limit) matchList.add(input.subSequence(index, input.length()).toString());
        int resultSize = matchList.size();
        if (limit == 0) while (resultSize > 0 && matchList.get(resultSize - 1).isEmpty()) resultSize--;
        String[] result = new String[resultSize];
        return matchList.subList(0, resultSize).toArray(result);
    }
    public Stream<String> splitAsStream(CharSequence input) { return java.util.Arrays.stream(split(input)); }

    /* ================= parser ================= */

    private PatternSyntaxException error(String msg) {
        return new PatternSyntaxException(msg + " near index " + pos + "\n" + pattern);
    }
    private boolean more() { return pos < src.length; }
    private char peek() { return src[pos]; }
    private boolean ci() { return (flags & CASE_INSENSITIVE) != 0; }

    /* returns {first, last} of a chain whose last node's next == tail */
    private Node[] parseAlternation(Node tail) {
        List<Node> alts = new ArrayList<>();
        BranchConn conn = new BranchConn();
        conn.next = tail;
        for (;;) {
            Node seq = parseSequence(conn);
            alts.add(seq);
            if (more() && peek() == '|') { pos++; continue; }
            break;
        }
        if (alts.size() == 1) {
            Node n = alts.get(0);
            return new Node[] {n};
        }
        Branch b = new Branch(alts.toArray(new Node[0]));
        b.next = tail;
        return new Node[] {b};
    }

    /* parse until | or ) ; returns first node; chain ends at 'tail' */
    private Node parseSequence(Node tail) {
        List<Node[]> atoms = new ArrayList<>();  /* each: {head, last} where last.next to be linked */
        while (more()) {
            char c = peek();
            if (c == '|' || c == ')') break;
            Node[] atom = parseQuantified();
            if (atom != null) atoms.add(atom);
        }
        Node next = tail;
        for (int i = atoms.size() - 1; i >= 0; i--) {
            Node[] a = atoms.get(i);
            a[1].next = next;
            next = a[0];
        }
        return next;
    }

    private Node[] parseQuantified() {
        Node[] atom = parseAtom();
        if (atom == null) return null;
        if (!more()) return atom;
        char c = peek();
        int min, max;
        if (c == '*') { min = 0; max = Integer.MAX_VALUE; pos++; }
        else if (c == '+') { min = 1; max = Integer.MAX_VALUE; pos++; }
        else if (c == '?') { min = 0; max = 1; pos++; }
        else if (c == '{' && pos + 1 < src.length && Character.isDigit(src[pos + 1])) {
            pos++;
            min = parseInt();
            max = min;
            if (more() && peek() == ',') {
                pos++;
                max = (more() && Character.isDigit(peek())) ? parseInt() : Integer.MAX_VALUE;
            }
            if (!more() || peek() != '}') throw error("Unclosed counted closure");
            pos++;
        } else return atom;
        int kind = 0;  /* 0 greedy, 1 lazy, 2 possessive */
        if (more() && peek() == '?') { kind = 1; pos++; }
        else if (more() && peek() == '+') { kind = 2; pos++; }
        if (atom[0] instanceof CharProperty && atom[0] == atom[1]) {
            Curly cu = new Curly((CharProperty) atom[0], min, max, kind);
            return new Node[] {cu, cu};
        }
        Loop loop = new Loop(loopCount++, min, max, kind);
        LoopTail lt = new LoopTail(loop);
        atom[1].next = lt;
        loop.body = atom[0];
        return new Node[] {loop, loop};
    }

    private int parseInt() {
        int v = 0;
        while (more() && Character.isDigit(peek())) v = v * 10 + (src[pos++] - '0');
        return v;
    }

    private Node[] single(Node n) { return new Node[] {n, n}; }

    private Node[] parseAtom() {
        char c = src[pos++];
        switch (c) {
            case '(': return parseGroup();
            case '[': return single(parseClass());
            case '.': {
                final boolean dotall = (flags & DOTALL) != 0;
                return single(new CharProperty() { boolean is(int ch) { return dotall || (ch != '\n' && ch != '\r'); } });
            }
            case '^': return single(new Caret((flags & MULTILINE) != 0));
            case '$': return single(new Dollar((flags & MULTILINE) != 0));
            case '\\': return parseEscape(false);
            case '*': case '+': case '?':
                throw error("Dangling meta character '" + c + "'");
            default: return single(literal(c));
        }
    }

    private CharProperty literal(final int c) {
        if (ci() && Character.isLetter(c)) {
            final int lc = Character.toLowerCase(c), uc = Character.toUpperCase(c);
            return new CharProperty() { boolean is(int ch) { return ch == lc || ch == uc; } };
        }
        return new CharProperty() { boolean is(int ch) { return ch == c; } };
    }

    private Node[] parseGroup() {
        int capture = -1;
        String name = null;
        if (more() && peek() == '?') {
            pos++;
            char t = src[pos++];
            switch (t) {
                case ':': break;
                case '=': case '!': {
                    Node[] body = parseAlternation(new LookTail());
                    expect(')');
                    return single(new LookAhead(body[0], t == '='));
                }
                case '>': {
                    Node[] body = parseAlternation(new LookTail());
                    expect(')');
                    return single(new Atomic(body[0]));
                }
                case '<': {
                    if (more() && (peek() == '=' || peek() == '!')) {
                        char k = src[pos++];
                        LookBehindEnd end = new LookBehindEnd();
                        Node[] body = parseAlternation(end);
                        expect(')');
                        return single(new LookBehind(body[0], end, k == '='));
                    }
                    StringBuilder sb = new StringBuilder();
                    while (more() && peek() != '>') sb.append(src[pos++]);
                    expect('>');
                    name = sb.toString();
                    capture = ++groupCount;
                    namedGroups.put(name, capture);
                    break;
                }
                default: {
                    /* inline flags (?i) (?s) (?m) (?x) or (?i:...) */
                    pos--;
                    boolean on = true;
                    int saved = flags;
                    while (more() && peek() != ')' && peek() != ':') {
                        char f = src[pos++];
                        if (f == '-') { on = false; continue; }
                        int bit = f == 'i' ? CASE_INSENSITIVE : f == 's' ? DOTALL : f == 'm' ? MULTILINE
                            : f == 'x' ? COMMENTS : f == 'u' ? UNICODE_CASE : f == 'd' ? UNIX_LINES : 0;
                        if (bit == 0) throw error("Unknown inline modifier");
                        if (on) flags |= bit; else flags &= ~bit;
                    }
                    if (!more()) throw error("Unclosed group");
                    if (peek() == ')') { pos++; return null; }
                    pos++;
                    Node[] body = parseAlternation(new GroupEnd());
                    expect(')');
                    flags = saved;
                    return wrapNonCapture(body[0]);
                }
            }
        } else {
            capture = ++groupCount;
        }
        if (capture < 0) {
            Node[] body = parseAlternation(new GroupEnd());
            expect(')');
            return wrapNonCapture(body[0]);
        }
        GroupTail tailNode = new GroupTail(capture);
        Node[] body = parseAlternation(tailNode);
        expect(')');
        GroupHead head = new GroupHead(capture);
        head.next = body[0];
        return new Node[] {head, tailNode};
    }

    /* a non-capturing group: body ends with GroupEnd marker we relink */
    private Node[] wrapNonCapture(Node body) {
        /* find the GroupEnd marker(s) - they are shared through BranchConn so relinking the marker works */
        GroupEnd end = findEnd(body);
        if (end == null) {
            Node n = new Empty();
            return single(n);
        }
        return new Node[] {body, end};
    }
    private GroupEnd findEnd(Node n) {
        java.util.IdentityHashMap<Node, Boolean> seen = new java.util.IdentityHashMap<>();
        java.util.ArrayDeque<Node> work = new java.util.ArrayDeque<>();
        work.add(n);
        while (!work.isEmpty()) {
            Node x = work.poll();
            if (x == null || seen.containsKey(x)) continue;
            seen.put(x, Boolean.TRUE);
            if (x instanceof GroupEnd) return (GroupEnd) x;
            if (x instanceof Branch) for (Node a : ((Branch) x).alts) work.add(a);
            if (x instanceof Loop) work.add(((Loop) x).body);
            if (!(x instanceof LoopTail)) work.add(x.next);
        }
        return null;
    }

    private void expect(char c) {
        if (!more() || src[pos] != c) throw error("Expected '" + c + "'");
        pos++;
    }

    private Node[] parseEscape(boolean inClass) {
        char c = src[pos++];
        switch (c) {
            case 'd': return single(new CharProperty() { boolean is(int ch) { return ch >= '0' && ch <= '9'; } });
            case 'D': return single(new CharProperty() { boolean is(int ch) { return !(ch >= '0' && ch <= '9'); } });
            case 'w': return single(new CharProperty() { boolean is(int ch) { return isWord(ch); } });
            case 'W': return single(new CharProperty() { boolean is(int ch) { return !isWord(ch); } });
            case 's': return single(new CharProperty() { boolean is(int ch) { return isSpace(ch); } });
            case 'S': return single(new CharProperty() { boolean is(int ch) { return !isSpace(ch); } });
            case 'h': return single(new CharProperty() { boolean is(int ch) { return ch == ' ' || ch == '\t' || ch == 0xA0; } });
            case 'v': return single(new CharProperty() { boolean is(int ch) { return ch >= 0x0A && ch <= 0x0D; } });
            case 'R': return single(new CharProperty() { boolean is(int ch) { return ch == '\n' || ch == '\r'; } });
            case 'b': if (!inClass) return single(new WordBoundary(false)); return single(literal('\b'));
            case 'B': return single(new WordBoundary(true));
            case 'A': return single(new Begin());
            case 'z': return single(new End(false));
            case 'Z': return single(new End(true));
            case 'G': return single(new Begin());
            case 'p': case 'P': {
                final CharProperty p = parseProperty();
                if (c == 'P') return single(new CharProperty() { boolean is(int ch) { return !p.is(ch); } });
                return single(p);
            }
            case 'Q': {
                int end = pattern.indexOf("\\E", pos);
                String lit = end < 0 ? pattern.substring(pos) : pattern.substring(pos, end);
                pos = end < 0 ? src.length : end + 2;
                if (lit.isEmpty()) return null;
                return single(new Slice(lit.toCharArray(), ci()));
            }
            case 'k': {
                expect('<');
                StringBuilder sb = new StringBuilder();
                while (more() && peek() != '>') sb.append(src[pos++]);
                expect('>');
                Integer g = namedGroups.get(sb.toString());
                if (g == null) throw error("named capturing group <" + sb + "> does not exist");
                return single(new BackRef(g, ci()));
            }
            default:
                if (c >= '1' && c <= '9' && !inClass) {
                    int g = c - '0';
                    while (more() && Character.isDigit(peek()) && g * 10 + (peek() - '0') <= groupCount) g = g * 10 + (src[pos++] - '0');
                    return single(new BackRef(g, ci()));
                }
                return single(literal(escapeChar(c)));
        }
    }

    private int escapeChar(char c) {
        switch (c) {
            case 't': return '\t';
            case 'n': return '\n';
            case 'r': return '\r';
            case 'f': return '\f';
            case 'a': return 7;
            case 'e': return 27;
            case '0': {
                int v = 0;
                while (more() && peek() >= '0' && peek() <= '7') v = v * 8 + (src[pos++] - '0');
                return v;
            }
            case 'x': {
                if (more() && peek() == '{') {
                    pos++;
                    int v = 0;
                    while (more() && peek() != '}') v = v * 16 + Character.digit(src[pos++], 16);
                    pos++;
                    return v;
                }
                int v = Character.digit(src[pos], 16) * 16 + Character.digit(src[pos + 1], 16);
                pos += 2;
                return v;
            }
            case 'u': {
                int v = 0;
                for (int i = 0; i < 4; i++) v = v * 16 + Character.digit(src[pos++], 16);
                return v;
            }
            case 'c': return src[pos++] ^ 64;
            default:
                if (Character.isLetterOrDigit(c)) throw error("Illegal/unsupported escape sequence");
                return c;
        }
    }

    static boolean isWord(int ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_'; }
    static boolean isSpace(int ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == 0x0B || ch == '\f' || ch == '\r'; }

    private CharProperty parseProperty() {
        String name;
        if (more() && peek() == '{') {
            pos++;
            int end = pattern.indexOf('}', pos);
            if (end < 0) throw error("Unclosed character family");
            name = pattern.substring(pos, end);
            pos = end + 1;
        } else {
            name = String.valueOf(src[pos++]);
        }
        if (name.startsWith("Is")) name = name.substring(2);
        if (name.startsWith("java")) name = name.substring(4);
        switch (name) {
            case "Lower": case "Ll": case "LowerCase": return new CharProperty() { boolean is(int ch) { return Character.isLowerCase(ch); } };
            case "Upper": case "Lu": case "UpperCase": return new CharProperty() { boolean is(int ch) { return Character.isUpperCase(ch); } };
            case "ASCII": return new CharProperty() { boolean is(int ch) { return ch < 128; } };
            case "Alpha": case "L": case "Alphabetic": case "Letter": return new CharProperty() { boolean is(int ch) { return Character.isLetter(ch); } };
            case "Digit": case "Nd": case "N": return new CharProperty() { boolean is(int ch) { return Character.isDigit(ch); } };
            case "Alnum": return new CharProperty() { boolean is(int ch) { return Character.isLetterOrDigit(ch); } };
            case "Punct": case "P": return new CharProperty() { boolean is(int ch) { return ch < 128 && ch > 32 && !Character.isLetterOrDigit(ch) && ch != 127; } };
            case "Graph": return new CharProperty() { boolean is(int ch) { return ch > 32 && ch < 127; } };
            case "Print": return new CharProperty() { boolean is(int ch) { return ch >= 32 && ch < 127; } };
            case "Blank": return new CharProperty() { boolean is(int ch) { return ch == ' ' || ch == '\t'; } };
            case "Cntrl": case "Cc": return new CharProperty() { boolean is(int ch) { return ch < 32 || ch == 127; } };
            case "XDigit": return new CharProperty() { boolean is(int ch) { return Character.digit(ch, 16) >= 0; } };
            case "Space": case "White_Space": case "Whitespace": return new CharProperty() { boolean is(int ch) { return Character.isWhitespace(ch); } };
            default: throw error("Unknown character property name {" + name + "}");
        }
    }

    private CharProperty parseClass() {
        boolean negate = false;
        if (more() && peek() == '^') { negate = true; pos++; }
        final List<CharProperty> items = new ArrayList<>();
        boolean first = true;
        CharProperty intersect = null;
        while (more()) {
            char c = src[pos];
            if (c == ']' && !first) break;
            first = false;
            if (c == '[') {
                pos++;
                items.add(parseClass());
                continue;
            }
            if (c == '&' && pos + 1 < src.length && src[pos + 1] == '&') {
                pos += 2;
                CharProperty left = union(items);
                CharProperty right;
                if (more() && peek() == '[') { pos++; right = parseClass(); }
                else right = parseClassRest();
                final CharProperty l = left, r = right;
                items.clear();
                items.add(new CharProperty() { boolean is(int ch) { return l.is(ch) && r.is(ch); } });
                if (more() && peek() == ']') break;
                continue;
            }
            int lo;
            pos++;
            if (c == '\\') {
                char e = src[pos];
                if ("dDwWsSpPhv".indexOf(e) >= 0) {
                    Node[] n = parseEscape(true);
                    items.add((CharProperty) n[0]);
                    continue;
                }
                if (e == 'Q') {
                    pos++;
                    int end = pattern.indexOf("\\E", pos);
                    String lit = end < 0 ? pattern.substring(pos) : pattern.substring(pos, end);
                    pos = end < 0 ? src.length : end + 2;
                    for (char lc : lit.toCharArray()) items.add(literal(lc));
                    continue;
                }
                pos++;
                lo = escapeChar(e);
            } else lo = c;
            if (more() && peek() == '-' && pos + 1 < src.length && src[pos + 1] != ']') {
                pos++;
                int hi;
                char h = src[pos++];
                if (h == '\\') hi = escapeChar(src[pos++]);
                else hi = h;
                if (hi < lo) throw error("Illegal character range");
                final int a = lo, b = hi;
                final boolean ic = ci();
                items.add(new CharProperty() {
                    boolean is(int ch) {
                        if (ch >= a && ch <= b) return true;
                        if (ic) {
                            int u = Character.toUpperCase(ch), l = Character.toLowerCase(ch);
                            return (u >= a && u <= b) || (l >= a && l <= b);
                        }
                        return false;
                    }
                });
            } else {
                items.add(literal(lo));
            }
        }
        if (!more()) throw error("Unclosed character class");
        pos++;  /* ] */
        final CharProperty u = union(items);
        if (negate) return new CharProperty() { boolean is(int ch) { return !u.is(ch); } };
        return u;
    }
    private CharProperty parseClassRest() {
        /* parse items until ']' without consuming it */
        List<CharProperty> items = new ArrayList<>();
        while (more() && peek() != ']') {
            char c = src[pos++];
            if (c == '\\') {
                Node[] n = parseEscape(true);
                items.add((CharProperty) n[0]);
            } else items.add(literal(c));
        }
        return union(items);
    }
    private static CharProperty union(final List<CharProperty> items) {
        final CharProperty[] arr = items.toArray(new CharProperty[0]);
        if (arr.length == 1) return arr[0];
        return new CharProperty() {
            boolean is(int ch) {
                for (CharProperty p : arr) if (p.is(ch)) return true;
                return false;
            }
        };
    }

    /* ================= nodes ================= */

    static abstract class Node {
        Node next;
        abstract boolean match(Matcher m, int i, CharSequence s);
    }
    static final class Accept extends Node {
        boolean match(Matcher m, int i, CharSequence s) {
            if (m.acceptMode == Matcher.ENDANCHOR && i != m.to) return false;
            m.last = i;
            m.groups[1] = i;
            return true;
        }
    }
    static final class Empty extends Node {
        boolean match(Matcher m, int i, CharSequence s) { return next.match(m, i, s); }
    }
    static final class GroupEnd extends Node {
        boolean match(Matcher m, int i, CharSequence s) { return next.match(m, i, s); }
    }
    static final class BranchConn extends Node {
        boolean match(Matcher m, int i, CharSequence s) { return next.match(m, i, s); }
    }
    static abstract class CharProperty extends Node {
        abstract boolean is(int ch);
        boolean match(Matcher m, int i, CharSequence s) {
            return i < m.to && is(s.charAt(i)) && next.match(m, i + 1, s);
        }
    }
    static final class Slice extends Node {
        final char[] buf;
        final boolean ci;
        Slice(char[] buf, boolean ci) { this.buf = buf; this.ci = ci; }
        boolean match(Matcher m, int i, CharSequence s) {
            int n = buf.length;
            if (i + n > m.to) return false;
            for (int k = 0; k < n; k++) {
                char c = s.charAt(i + k);
                if (c != buf[k] && !(ci && Character.toLowerCase(c) == Character.toLowerCase(buf[k]))) return false;
            }
            return next.match(m, i + n, s);
        }
    }
    static final class Caret extends Node {
        final boolean multi;
        Caret(boolean multi) { this.multi = multi; }
        boolean match(Matcher m, int i, CharSequence s) {
            if (i == m.from || (multi && i > 0 && i < m.to && s.charAt(i - 1) == '\n') || (multi && i > 0 && i == m.to && s.charAt(i - 1) == '\n' && false))
                return next.match(m, i, s);
            return false;
        }
    }
    static final class Dollar extends Node {
        final boolean multi;
        Dollar(boolean multi) { this.multi = multi; }
        boolean match(Matcher m, int i, CharSequence s) {
            if (i == m.to) return next.match(m, i, s);
            if (multi) {
                if (s.charAt(i) == '\n') return next.match(m, i, s);
                return false;
            }
            if (i == m.to - 1 && s.charAt(i) == '\n') return next.match(m, i, s);
            return false;
        }
    }
    static final class Begin extends Node {
        boolean match(Matcher m, int i, CharSequence s) { return i == m.from && next.match(m, i, s); }
    }
    static final class End extends Node {
        final boolean allowNl;
        End(boolean allowNl) { this.allowNl = allowNl; }
        boolean match(Matcher m, int i, CharSequence s) {
            if (i == m.to || (allowNl && i == m.to - 1 && s.charAt(i) == '\n')) return next.match(m, i, s);
            return false;
        }
    }
    static final class WordBoundary extends Node {
        final boolean negate;
        WordBoundary(boolean negate) { this.negate = negate; }
        boolean match(Matcher m, int i, CharSequence s) {
            boolean left = i > m.from && isWord(s.charAt(i - 1));
            boolean right = i < m.to && isWord(s.charAt(i));
            return ((left != right) != negate) && next.match(m, i, s);
        }
    }
    static final class GroupHead extends Node {
        final int g;
        GroupHead(int g) { this.g = g; }
        boolean match(Matcher m, int i, CharSequence s) {
            int save = m.starts[g];
            m.starts[g] = i;
            if (next.match(m, i, s)) return true;
            m.starts[g] = save;
            return false;
        }
    }
    static final class GroupTail extends Node {
        final int g;
        GroupTail(int g) { this.g = g; }
        boolean match(Matcher m, int i, CharSequence s) {
            int s0 = m.groups[g * 2], e0 = m.groups[g * 2 + 1];
            m.groups[g * 2] = m.starts[g];
            m.groups[g * 2 + 1] = i;
            if (next.match(m, i, s)) return true;
            m.groups[g * 2] = s0;
            m.groups[g * 2 + 1] = e0;
            return false;
        }
    }
    static final class Branch extends Node {
        final Node[] alts;
        Branch(Node[] alts) { this.alts = alts; }
        boolean match(Matcher m, int i, CharSequence s) {
            for (Node a : alts) if (a.match(m, i, s)) return true;
            return false;
        }
    }
    static final class BackRef extends Node {
        final int g;
        final boolean ci;
        BackRef(int g, boolean ci) { this.g = g; this.ci = ci; }
        boolean match(Matcher m, int i, CharSequence s) {
            int st = m.groups[g * 2], en = m.groups[g * 2 + 1];
            if (st < 0) return false;
            int n = en - st;
            if (i + n > m.to) return false;
            for (int k = 0; k < n; k++) {
                char a = s.charAt(st + k), b = s.charAt(i + k);
                if (a != b && !(ci && Character.toLowerCase(a) == Character.toLowerCase(b))) return false;
            }
            return next.match(m, i + n, s);
        }
    }
    static final class Curly extends Node {
        final CharProperty atom;
        final int min, max, kind;
        Curly(CharProperty atom, int min, int max, int kind) { this.atom = atom; this.min = min; this.max = max; this.kind = kind; }
        boolean match(Matcher m, int i, CharSequence s) {
            int j = i, count = 0;
            while (count < min) {
                if (j >= m.to || !atom.is(s.charAt(j))) return false;
                j++;
                count++;
            }
            if (kind == 1) {  /* lazy */
                for (;;) {
                    if (next.match(m, j, s)) return true;
                    if (count >= max || j >= m.to || !atom.is(s.charAt(j))) return false;
                    j++;
                    count++;
                }
            }
            int start = j;
            while (count < max && j < m.to && atom.is(s.charAt(j))) { j++; count++; }
            if (kind == 2) return next.match(m, j, s);
            for (; j >= start; j--) if (next.match(m, j, s)) return true;
            return false;
        }
    }
    static final class Loop extends Node {
        final int id, min, max, kind;
        Node body;
        Loop(int id, int min, int max, int kind) { this.id = id; this.min = min; this.max = max; this.kind = kind; }
        boolean match(Matcher m, int i, CharSequence s) {
            int sc = m.loopCount[id], sp = m.loopPos[id];
            m.loopCount[id] = 0;
            m.loopPos[id] = -1;
            boolean r = iterate(m, i, s);
            m.loopCount[id] = sc;
            m.loopPos[id] = sp;
            return r;
        }
        boolean iterate(Matcher m, int i, CharSequence s) {
            int c = m.loopCount[id], lastPos = m.loopPos[id];
            if (c < min) {
                m.loopCount[id] = c + 1;
                m.loopPos[id] = i;
                boolean r = body.match(m, i, s);
                m.loopCount[id] = c;
                m.loopPos[id] = lastPos;
                return r;
            }
            boolean canIterate = c < max && i != lastPos;
            if (kind == 1) {
                if (next.match(m, i, s)) return true;
                if (!canIterate) return false;
                m.loopCount[id] = c + 1;
                m.loopPos[id] = i;
                boolean r = body.match(m, i, s);
                m.loopCount[id] = c;
                m.loopPos[id] = lastPos;
                return r;
            }
            if (canIterate) {
                m.loopCount[id] = c + 1;
                m.loopPos[id] = i;
                boolean r = body.match(m, i, s);
                m.loopCount[id] = c;
                m.loopPos[id] = lastPos;
                if (r) return true;
            }
            return next.match(m, i, s);
        }
    }
    static final class LoopTail extends Node {
        final Loop loop;
        LoopTail(Loop loop) { this.loop = loop; }
        boolean match(Matcher m, int i, CharSequence s) { return loop.iterate(m, i, s); }
    }
    static final class LookTail extends Node {
        boolean match(Matcher m, int i, CharSequence s) { m.lookEnd = i; return true; }
    }
    static final class LookAhead extends Node {
        final Node body;
        final boolean positive;
        LookAhead(Node body, boolean positive) { this.body = body; this.positive = positive; }
        boolean match(Matcher m, int i, CharSequence s) {
            int savedTo = m.to;
            int savedMode = m.acceptMode;
            m.acceptMode = Matcher.NOANCHOR;
            boolean r = body.match(m, i, s);
            m.acceptMode = savedMode;
            m.to = savedTo;
            return (r == positive) && next.match(m, i, s);
        }
    }
    static final class Atomic extends Node {
        final Node body;
        Atomic(Node body) { this.body = body; }
        boolean match(Matcher m, int i, CharSequence s) {
            int savedMode = m.acceptMode;
            m.acceptMode = Matcher.NOANCHOR;
            boolean r = body.match(m, i, s);
            m.acceptMode = savedMode;
            return r && next.match(m, m.lookEnd, s);
        }
    }
    static final class LookBehindEnd extends Node {
        boolean match(Matcher m, int i, CharSequence s) { return i == m.lookBehindTarget; }
    }
    static final class LookBehind extends Node {
        final Node body;
        final LookBehindEnd end;
        final boolean positive;
        LookBehind(Node body, LookBehindEnd end, boolean positive) { this.body = body; this.end = end; this.positive = positive; }
        boolean match(Matcher m, int i, CharSequence s) {
            int savedTarget = m.lookBehindTarget;
            m.lookBehindTarget = i;
            boolean found = false;
            for (int j = i; j >= m.from && !found; j--) found = body.match(m, j, s);
            m.lookBehindTarget = savedTarget;
            return (found == positive) && next.match(m, i, s);
        }
    }
}
