import java.util.*;
import java.util.function.*;

interface Shape { double area(); default String describe() { return getClass().getSimpleName() + " area=" + String.format("%.2f", area()); } }
abstract class Base implements Shape {
    protected final String name;
    static int created;
    Base(String name) { this.name = name; created++; }
    public abstract double area();
    @Override public String toString() { return name + "[" + describe() + "]"; }
}
class Rect extends Base {
    final double w, h;
    Rect(double w, double h) { super("rect"); this.w = w; this.h = h; }
    public double area() { return w * h; }
}
class Square extends Rect {
    Square(double s) { super(s, s); }
    @Override public String describe() { return "square " + super.describe(); }
}
enum Planet {
    MERCURY(3.303e+23, 2.4397e6), EARTH(5.976e+24, 6.37814e6);
    private final double mass, radius;
    Planet(double mass, double radius) { this.mass = mass; this.radius = radius; }
    double gravity() { return 6.67300E-11 * mass / (radius * radius); }
}
record Point(int x, int y) {
    Point { if (x < 0) throw new IllegalArgumentException("x<0"); }
    int dist() { return Math.abs(x) + Math.abs(y); }
    static Point origin() { return new Point(0, 0); }
}

public class JcTest {
    static int fails, passes;
    static void check(String what, Object got, Object want) {
        if (Objects.equals(got, want)) passes++;
        else { fails++; System.out.println("FAIL " + what + ": got " + got + " want " + want); }
    }

    int counter = 10;
    class Inner { int get() { return counter * 2; } }
    static class Nested { String hi() { return "nested"; } }

    static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
    static int sum(int... xs) { int s = 0; for (int x : xs) s += x; return s; }
    static <T extends Comparable<T>> T max(List<T> xs) {
        T best = xs.get(0);
        for (T x : xs) if (x.compareTo(best) > 0) best = x;
        return best;
    }
    static String tryFinally(int mode) {
        StringBuilder sb = new StringBuilder();
        try {
            sb.append("t");
            if (mode == 1) return sb.append("r").toString();
            if (mode == 2) throw new RuntimeException("boom");
            sb.append("n");
        } catch (RuntimeException e) {
            sb.append("c:" + e.getMessage());
        } finally {
            sb.append("f");
        }
        return sb.toString();
    }
    static String classify(Object o) {
        if (o instanceof Integer i && i > 10) return "big int " + i;
        if (o instanceof String s) return "string of " + s.length();
        return "other";
    }
    static String day(int d) {
        return switch (d) {
            case 1, 7 -> "weekend";
            case 2, 3, 4, 5, 6 -> {
                String w = "week";
                yield w + "day";
            }
            default -> "??";
        };
    }

    public static void main(String[] args) {
        // arithmetic & conversions
        int i = Integer.MAX_VALUE; i++;
        check("overflow", i, Integer.MIN_VALUE);
        long big = 1L << 40;
        check("long shift", big, 1099511627776L);
        check("int div", -7 / 2, -3);
        check("int rem", -7 % 2, -1);
        check("ushr", -1 >>> 28, 15);
        check("char math", (char) ('a' + 2), 'c');
        check("double", 0.1 + 0.2 > 0.3, true);
        byte b = (byte) 200;
        check("byte cast", b, (byte) -56);
        short sh = 10; sh += 5; sh *= 2;
        check("short compound", sh, (short) 30);
        char ch = 'x'; ch++;
        check("char inc", ch, 'y');
        int[] arr = {5, 3, 9, 1};
        arr[1] += 10; arr[2]--; ++arr[3];
        check("array compound", Arrays.toString(arr), "[5, 13, 8, 2]");
        int[][] grid = new int[3][4];
        grid[2][3] = 7;
        check("2d array", grid[2][3] + grid.length * 10 + grid[0].length, 41);
        String[][] jag = {{"a"}, {"b", "c"}};
        check("jagged", jag[1][1] + jag.length, "c2");
        double dd = 7; dd /= 2;
        check("double compound", dd, 3.5);
        long l = 5; l <<= 3; l |= 1;
        check("long compound", l, 41L);
        check("ternary boxing", (true ? 1 : 2.0), 1.0);
        Integer boxed = 127, boxed2 = 127;
        check("box cache", boxed == boxed2, true);
        int unb = boxed + 1;
        check("unbox", unb, 128);
        Integer cnt = 0; cnt++; cnt += 5;
        check("boxed inc", cnt, 6);
        // strings
        String s = "Hello";
        s += ", " + 42 + '!' + 1.5 + true + null;
        check("concat", s, "Hello, 42!1.5truenull");
        check("switch str", switch (s.substring(0, 5)) { case "Hello" -> 1; default -> 0; }, 1);
        String tb = """
            Line one
              indented
            end""";
        check("text block", tb, "Line one\n  indented\nend");
        check("format", String.format("%5.1f|%-4d|%s", 3.14159, 42, "x"), "  3.1|42  |x");
        check("chars", "abc".chars().sum(), 294);
        // OOP
        List<Shape> shapes = new ArrayList<>();
        shapes.add(new Rect(2, 3));
        shapes.add(new Square(2));
        shapes.add(() -> 1.5);
        double total = 0;
        for (Shape sp : shapes) total += sp.area();
        check("polymorphism", total, 11.5);
        check("super call", shapes.get(1).describe(), "square Square area=4.00");
        check("static count", Base.created, 2);
        check("toString", shapes.get(0).toString(), "rect[Rect area=6.00]");
        JcTest t = new JcTest();
        JcTest.Inner in = t.new Inner();
        t.counter = 21;
        check("inner", in.get(), 42);
        check("nested", new Nested().hi(), "nested");
        // enums
        check("enum", Planet.EARTH.ordinal() + Planet.valueOf("MERCURY").name(), "1MERCURY");
        check("enum values", Planet.values().length, 2);
        check("enum method", Math.round(Planet.EARTH.gravity() * 100), 980L);
        Planet p = Planet.MERCURY;
        String ps = switch (p) { case MERCURY -> "hot"; case EARTH -> "home"; };
        check("enum switch", ps, "hot");
        switch (p) { case EARTH: check("old enum switch", 0, 1); break; default: passes++; }
        // records
        Point pt = new Point(3, -4);
        check("record", pt.toString(), "Point[x=3, y=-4]");
        check("record eq", pt.equals(new Point(3, -4)) && pt.hashCode() == new Point(3, -4).hashCode(), true);
        check("record method", pt.dist() + Point.origin().x(), 7);
        try { new Point(-1, 0); check("compact ctor", 0, 1); } catch (IllegalArgumentException e) { check("compact ctor", e.getMessage(), "x<0"); }
        // generics & collections
        Map<String, Integer> counts = new TreeMap<>();
        for (String w : "the cat and the hat and the bat".split(" ")) counts.merge(w, 1, Integer::sum);
        check("map", counts.toString(), "{and=2, bat=1, cat=1, hat=1, the=3}");
        List<Integer> nums = new ArrayList<>(List.of(5, 2, 8, 1));
        Collections.sort(nums);
        check("sort", nums.toString(), "[1, 2, 5, 8]");
        nums.sort(Comparator.reverseOrder());
        check("reverse", nums.get(0), 8);
        check("generic max", max(Arrays.asList("pear", "apple", "zoo")), "zoo");
        Map<Integer, List<String>> groups = new HashMap<>();
        groups.computeIfAbsent(1, k -> new ArrayList<>()).add("a");
        groups.computeIfAbsent(1, k -> new ArrayList<>()).add("b");
        check("computeIfAbsent", groups.get(1).size(), 2);
        Deque<Integer> stack = new ArrayDeque<>();
        stack.push(1); stack.push(2);
        check("deque", stack.pop(), 2);
        Iterator<Integer> it = nums.iterator();
        int itsum = 0;
        while (it.hasNext()) { int v = it.next(); if (v == 2) it.remove(); else itsum += v; }
        check("iterator", itsum + nums.size() * 100, 314);
        // lambdas & functional
        int base = 100;
        Function<Integer, Integer> add = x -> x + base;
        BiFunction<Integer, Integer, Integer> mul = (x, y) -> x * y;
        Supplier<String> sup = () -> "sup";
        UnaryOperator<String> up = String::toUpperCase;
        check("lambda capture", add.apply(5), 105);
        check("bifunction", mul.andThen(x -> x + 1).apply(3, 4), 13);
        check("supplier", sup.get() + up.apply("x"), "supX");
        Runnable r = () -> passes++;
        r.run();
        Predicate<String> empty = String::isEmpty;
        check("predicate", empty.negate().test("a"), true);
        IntBinaryOperator op = Math::max;
        check("method ref static", op.applyAsInt(3, 9), 9);
        Function<String, Integer> len = String::length;
        check("method ref unbound", len.apply("four"), 4);
        String prefix = "pre-";
        Function<String, String> pf = prefix::concat;
        check("method ref bound", pf.apply("x"), "pre-x");
        Supplier<List<String>> ls = ArrayList::new;
        check("ctor ref", ls.get().isEmpty(), true);
        IntFunction<int[]> mk = int[]::new;
        check("array ctor ref", mk.apply(3).length, 3);
        // streams
        List<String> words = List.of("alpha", "beta", "gamma", "delta");
        check("stream", words.stream().filter(w -> w.contains("a")).map(String::length).reduce(0, Integer::sum), 19);
        check("stream join", words.stream().map(w -> w.substring(0, 1)).sorted().collect(java.util.stream.Collectors.joining(",")), "a,b,d,g");
        check("intstream", java.util.stream.IntStream.rangeClosed(1, 5).map(x -> x * x).sum(), 55);
        // anonymous & local classes
        int captured = 7;
        Comparator<String> byLen = new Comparator<String>() {
            @Override public int compare(String a, String b2) { return Integer.compare(a.length(), b2.length()) * captured; }
        };
        List<String> ws = new ArrayList<>(words);
        ws.sort(byLen.thenComparing(Comparator.naturalOrder()));
        check("anon class", ws.toString(), "[beta, alpha, delta, gamma]");
        class Acc { int total; void add(int v) { total += v * captured; } }
        Acc acc = new Acc();
        acc.add(2); acc.add(3);
        check("local class", acc.total, 35);
        // control flow
        int found = -1;
        outer:
        for (int a = 0; a < 5; a++) {
            for (int c = 0; c < 5; c++) {
                if (a * c == 6) { found = a * 10 + c; break outer; }
                if (c > a) continue outer;
            }
        }
        check("labeled break", found, 23);
        int k = 0;
        do { k += 3; } while (k < 10);
        check("do while", k, 12);
        check("try finally 0", tryFinally(0), "tnf");
        check("try finally 1", tryFinally(1), "tr");
        check("try finally 2", tryFinally(2), "tc:boomf");
        check("pattern", classify(42) + "/" + classify("hey") + "/" + classify(3), "big int 42/string of 3/other");
        check("switch expr", day(1) + day(3) + day(9), "weekendweekday??");
        check("fib", fib(15), 610);
        check("varargs", sum() + sum(1) + sum(1, 2, 3), 7);
        StringBuilder log = new StringBuilder();
        try (AutoCloseable c1 = () -> log.append("c1"); AutoCloseable c2 = () -> log.append("c2")) {
            log.append("body;");
        } catch (Exception e) { log.append("ex"); }
        check("try with resources", log.toString(), "body;c2c1");
        try {
            Object o = "str";
            Integer bad = (Integer) o;
            check("cce", bad, null);
        } catch (ClassCastException e) { passes++; }
        try { int[] z = new int[2]; z[5] = 1; } catch (ArrayIndexOutOfBoundsException e) { passes++; }
        try { String n = null; n.length(); } catch (NullPointerException e) { passes++; }
        int x = 0;
        switch (3) { case 1: x += 1; case 3: x += 3; case 4: x += 4; break; case 5: x += 5; }
        check("fallthrough", x, 7);
        char grade = 'B';
        switch (grade) { case 'A' -> x = 100; case 'B', 'C' -> x = 50; default -> x = 0; }
        check("char switch", x, 50);
        long lv = 3_000_000_000L;
        check("long literal", lv / 1000, 3000000L);
        check("hex/bin/oct", 0xFF + 0b101 + 010, 268);
        check("float", (float) 1 / 3 * 3, 1.0f);
        check("math", Math.sqrt(16) + Math.pow(2, 10) + Math.floorMod(-7, 3), 1030.0);
        check("ternary chain", x > 40 ? x > 60 ? "hi" : "mid" : "lo", "mid");
        check("bool ops", (true ^ false) & !(false | false), true);
        Object[] objs = {1, "two", 3.0, 'c', null};
        check("object array", objs.length + String.valueOf(objs[1]), "5two");
        System.out.println("passed=" + passes + " failed=" + fails);
    }
}
