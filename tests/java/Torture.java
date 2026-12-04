import java.util.*;
import java.util.function.*;
import java.util.stream.*;
import java.io.*;
import java.math.*;

/** Broad functional test of the VM and runtime library. Prints "OK n" lines; failures print "FAIL". */
public class Torture {
    static int passed, failed;

    static void check(String name, boolean cond) {
        if (cond) passed++;
        else { failed++; System.out.println("FAIL " + name); }
    }
    static void eq(String name, Object a, Object b) {
        if (Objects.equals(a, b)) passed++;
        else { failed++; System.out.println("FAIL " + name + ": got <" + a + "> expected <" + b + ">"); }
    }

    interface Shape { double area(); default String kind() { return "shape"; } }
    static abstract class Base implements Shape { public String toString() { return kind() + ":" + area(); } }
    static class Sq extends Base { final double s; Sq(double s) { this.s = s; } public double area() { return s * s; } public String kind() { return "sq"; } }
    static class Circ extends Base { final double r; Circ(double r) { this.r = r; } public double area() { return Math.PI * r * r; } }
    enum Color { RED, GREEN, BLUE; Color next() { return values()[(ordinal() + 1) % values().length]; } }

    static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
    static int depth(int n) { return n == 0 ? 0 : 1 + depth(n - 1); }

    static class Counter { int n; synchronized void inc() { n++; } }

    public static void main(String[] args) throws Exception {
        // arithmetic
        eq("int overflow", Integer.MAX_VALUE + 1, Integer.MIN_VALUE);
        eq("div", -7 / 2, -3);
        eq("rem", -7 % 2, -1);
        eq("ldiv", Long.MIN_VALUE / -1, Long.MIN_VALUE);
        eq("shift", -1 >>> 28, 15);
        eq("lshift", 1L << 40, 1099511627776L);
        eq("d2i", (int) 3.99e10, Integer.MAX_VALUE);
        eq("d2i nan", (int) Double.NaN, 0);
        eq("f2l", (long) -2.5f, -2L);
        eq("char math", (char) ('a' + 1), 'b');
        eq("double str", String.valueOf(0.1 + 0.2), "0.30000000000000004");
        eq("double str2", Double.toString(1e21), "1.0E21");
        eq("double str3", Double.toString(100.0), "100.0");
        eq("double str4", Double.toString(0.001), "0.001");
        eq("double str5", Double.toString(1.0E-4), "1.0E-4");
        eq("float str", Float.toString(0.1f), "0.1");
        eq("parse", Double.parseDouble("3.25"), 3.25);
        eq("parseInt", Integer.parseInt("-1234"), -1234);
        eq("hex", Integer.toHexString(-1), "ffffffff");
        eq("bin", Long.toBinaryString(5), "101");
        eq("math", Math.sqrt(16.0), 4.0);
        eq("round", Math.round(2.5), 3L);
        eq("floorMod", Math.floorMod(-7, 3), 2);
        try { int z = 0; int x = 5 / z; check("div0", false); } catch (ArithmeticException e) { check("div0", e.getMessage().equals("/ by zero")); }

        // strings
        String s = "Hello, World";
        eq("upper", s.toUpperCase(), "HELLO, WORLD");
        eq("substr", s.substring(7), "World");
        eq("indexOf", s.indexOf("World"), 7);
        eq("replace", s.replace("l", "L"), "HeLLo, WorLd");
        eq("split", Arrays.toString("a,b,,c".split(",")), "[a, b, , c]");
        eq("split regex", Arrays.toString("a1b22c333d".split("\\d+")), "[a, b, c, d]");
        eq("join", String.join("-", "x", "y", "z"), "x-y-z");
        eq("format", String.format("%5d|%-5s|%.2f|%x|%08.3f|%,d", 42, "ab", 3.14159, 255, -3.5, 1234567), "   42|ab   |3.14|ff|-003.500|1,234,567");
        eq("sb", new StringBuilder("abc").reverse().insert(0, 1).append('!').toString(), "1cba!");
        eq("switch", sw("two"), 2);
        eq("intern", new String("x").intern() == "x", true);
        eq("chars", "abc".chars().sum(), 294);
        eq("repeat", "ab".repeat(3), "ababab");
        eq("strip", "  hi  ".strip(), "hi");
        eq("regex", "2024-01-15".matches("\\d{4}-\\d{2}-\\d{2}"), true);
        eq("regex2", "foo bar  baz".replaceAll("\\s+", "_"), "foo_bar_baz");
        eq("regex groups", groups("key=value"), "key/value");
        eq("utf8", new String("héllo€".getBytes("UTF-8"), "UTF-8"), "héllo€");

        // objects, interfaces, virtual dispatch
        List<Shape> shapes = new ArrayList<>();
        shapes.add(new Sq(2));
        shapes.add(new Circ(1));
        eq("virtual", shapes.get(0).toString(), "sq:4.0");
        eq("default method", shapes.get(1).kind(), "shape");
        check("instanceof", shapes.get(1) instanceof Base);
        try { Object o = "str"; Integer i = (Integer) o; check("cce", false); } catch (ClassCastException e) { check("cce", true); }
        eq("enum", Color.BLUE.next(), Color.RED);
        eq("enum valueOf", Color.valueOf("GREEN").ordinal(), 1);
        eq("enum switch", enumSwitch(Color.GREEN), "g");

        // arrays
        int[][] grid = new int[3][4];
        grid[2][3] = 7;
        eq("multiarray", grid[2][3] + grid.length + grid[0].length, 14);
        int[] arr = {5, 3, 9, 1, 7};
        Arrays.sort(arr);
        eq("sort", Arrays.toString(arr), "[1, 3, 5, 7, 9]");
        eq("bsearch", Arrays.binarySearch(arr, 7), 3);
        try { arr[5] = 1; check("aioobe", false); } catch (ArrayIndexOutOfBoundsException e) { check("aioobe", true); }
        Object[] oa = new String[1];
        try { oa[0] = 1; check("ase", false); } catch (ArrayStoreException e) { check("ase", true); }
        eq("clone", arr.clone()[4], 9);

        // collections
        Map<String, Integer> m = new HashMap<>();
        for (String w : "the quick brown fox jumps over the lazy dog the end".split(" ")) m.merge(w, 1, Integer::sum);
        eq("hashmap", m.get("the"), 3);
        TreeMap<String, Integer> tm = new TreeMap<>(m);
        eq("treemap", tm.firstKey() + tm.lastKey(), "brownthe");
        eq("treemap floor", tm.floorKey("m"), "lazy");
        Deque<Integer> dq = new ArrayDeque<>();
        dq.push(1); dq.addLast(2); dq.addFirst(0);
        eq("deque", dq.toString(), "[0, 1, 2]");
        PriorityQueue<Integer> pq = new PriorityQueue<>(Comparator.reverseOrder());
        pq.addAll(Arrays.asList(4, 1, 9, 3));
        eq("pq", pq.poll() + "," + pq.poll(), "9,4");
        LinkedList<String> ll = new LinkedList<>(Arrays.asList("a", "b", "c"));
        ll.remove(1);
        eq("linkedlist", ll, Arrays.asList("a", "c"));
        Set<Integer> hs = new HashSet<>(Arrays.asList(1, 2, 3, 2, 1));
        eq("hashset", hs.size(), 3);
        List<Integer> li = new ArrayList<>(Arrays.asList(5, 2, 8));
        Collections.sort(li);
        eq("collections.sort", li.toString(), "[2, 5, 8]");
        Iterator<Integer> it = li.iterator();
        it.next(); it.remove();
        eq("iter remove", li.toString(), "[5, 8]");
        try { for (Integer x : li) li.add(1); check("cme", false); } catch (ConcurrentModificationException e) { check("cme", true); }
        eq("list.of", List.of(1, 2, 3).size(), 3);
        eq("map.of", Map.of("a", 1).get("a"), 1);
        EnumMap<Color, String> em = new EnumMap<>(Color.class);
        em.put(Color.BLUE, "b");
        eq("enummap", em.toString(), "{BLUE=b}");
        eq("enumset", EnumSet.of(Color.RED, Color.BLUE).toString(), "[RED, BLUE]");

        // lambdas & streams
        Function<Integer, Integer> sq = x -> x * x;
        eq("lambda", sq.andThen(x -> x + 1).apply(5), 26);
        int base = 10;
        IntBinaryOperator add = (a, b) -> a + b + base;
        eq("capture", add.applyAsInt(1, 2), 13);
        Supplier<List<String>> sup = ArrayList::new;
        eq("ctor ref", sup.get().size(), 0);
        Function<String, Integer> len = String::length;
        eq("method ref", len.apply("abcd"), 4);
        BiFunction<String, String, Boolean> sw = String::startsWith;
        eq("unbound ref", sw.apply("hello", "he"), true);
        eq("stream", IntStream.rangeClosed(1, 10).filter(x -> x % 2 == 0).map(x -> x * x).sum(), 220);
        eq("collect", Stream.of("a", "bb", "cc", "ddd").collect(Collectors.groupingBy(String::length, Collectors.counting())).toString(), "{1=1, 2=2, 3=1}");
        eq("joining", Arrays.asList(3, 1, 2).stream().sorted().map(String::valueOf).collect(Collectors.joining(",", "[", "]")), "[1,2,3]");
        eq("iterate", Stream.iterate(1, x -> x * 2).limit(10).reduce(0, Integer::sum), 1023);
        eq("optional", Optional.of("x").map(String::toUpperCase).orElse("none"), "X");
        eq("comparator", Stream.of("pear", "fig", "apple").sorted(Comparator.comparing(String::length).thenComparing(Comparator.reverseOrder())).collect(Collectors.toList()).toString(), "[fig, pear, apple]");
        Runnable r = () -> passed++;
        r.run();

        // exceptions
        try {
            try { throw new IllegalStateException("inner"); }
            finally { passed++; }
        } catch (RuntimeException e) { eq("exc msg", e.getMessage(), "inner"); }
        try { Object o = null; o.hashCode(); } catch (NullPointerException e) { check("npe", true); }
        Exception chained = new RuntimeException("outer", new IOException("io"));
        eq("cause", chained.getCause().getMessage(), "io");
        check("stack trace", new Throwable().getStackTrace().length >= 1);
        eq("ste", new Throwable().getStackTrace()[0].getMethodName(), "main");
        try (AutoCloseable ac = () -> passed++) { passed++; }
        try { depth(100000); check("soe", false); } catch (StackOverflowError e) { check("soe", true); }

        // recursion / performance sanity
        eq("fib", fib(20), 6765);

        // threads
        Counter c = new Counter();
        Thread[] ts = new Thread[4];
        for (int i = 0; i < 4; i++) { ts[i] = new Thread(() -> { for (int k = 0; k < 1000; k++) c.inc(); }); ts[i].start(); }
        for (Thread t : ts) t.join();
        eq("threads", c.n, 4000);
        final Object lock = new Object();
        final int[] box = new int[1];
        Thread prod = new Thread(() -> { synchronized (lock) { box[0] = 42; lock.notifyAll(); } });
        synchronized (lock) { prod.start(); while (box[0] == 0) lock.wait(); }
        eq("wait/notify", box[0], 42);
        long t0 = System.currentTimeMillis();
        Thread.sleep(20);
        check("sleep", System.currentTimeMillis() - t0 >= 15);

        // I/O
        File f = new File("torture_test.txt");
        try (PrintWriter pw = new PrintWriter(new FileWriter(f))) { pw.println("line1"); pw.printf("n=%d%n", 7); }
        try (BufferedReader br = new BufferedReader(new FileReader(f))) {
            eq("readLine", br.readLine(), "line1");
            eq("readLine2", br.readLine(), "n=7");
            eq("eof", br.readLine(), null);
        }
        eq("file len", f.length(), 10L);
        check("delete", f.delete());
        check("exists", !f.exists());
        ByteArrayOutputStream bo = new ByteArrayOutputStream();
        DataOutputStream dos = new DataOutputStream(bo);
        dos.writeInt(0x12345678); dos.writeUTF("hé"); dos.writeDouble(2.5);
        DataInputStream dis = new DataInputStream(new ByteArrayInputStream(bo.toByteArray()));
        eq("data io", dis.readInt() + dis.readUTF() + dis.readDouble(), 305419896 + "hé" + 2.5);
        Scanner sc = new Scanner("12 abc 3.5\nnext line");
        eq("scanner", sc.nextInt() + sc.next() + sc.nextDouble() + sc.nextLine() + "|" + sc.nextLine(), "12abc3.5|next line");

        // math
        eq("bigint", BigInteger.valueOf(2).pow(100).toString(), "1267650600228229401496703205376");
        eq("bigint div", new BigInteger("123456789012345678901234567890").divide(new BigInteger("987654321")).toString(), "124999998873437499901");
        eq("factorial", fact(25).toString(), "15511210043330985984000000");
        eq("bigdec", new BigDecimal("1.10").add(new BigDecimal("2.205")).toString(), "3.305");
        eq("bigdec div", BigDecimal.ONE.divide(new BigDecimal("3"), 5, RoundingMode.HALF_UP).toString(), "0.33333");
        eq("prime", BigInteger.valueOf(1000003).isProbablePrime(10), true);

        // misc
        Random rnd = new Random(42);
        eq("random", rnd.nextInt(100), 30);
        check("hashCode", "abc".hashCode() == 96354);
        Object o = new Object();
        check("identity", o.hashCode() == System.identityHashCode(o));
        eq("class name", new int[0].getClass().getName(), "[I");
        eq("simple name", Torture.class.getSimpleName(), "Torture");
        eq("forName", Class.forName("java.util.ArrayList").newInstance().getClass(), ArrayList.class);
        System.gc();
        List<int[]> garbage = new ArrayList<>();
        for (int i = 0; i < 4000; i++) { garbage.add(new int[100]); if (garbage.size() > 20) garbage.clear(); }
        check("gc survived", true);
        List<java.lang.ref.WeakReference<Object>> wrs = makeWeak(100);
        System.gc();
        int cleared = 0;
        for (java.lang.ref.WeakReference<Object> w : wrs) if (w.get() == null) cleared++;
        check("weakref cleared", cleared > 90);

        System.out.println("passed=" + passed + " failed=" + failed);
        System.out.println(failed == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    }

    static List<java.lang.ref.WeakReference<Object>> makeWeak(int n) {
        List<java.lang.ref.WeakReference<Object>> l = new ArrayList<>();
        for (int i = 0; i < n; i++) l.add(new java.lang.ref.WeakReference<>(new Object()));
        return l;
    }
    static BigInteger fact(int n) { BigInteger r = BigInteger.ONE; for (int i = 2; i <= n; i++) r = r.multiply(BigInteger.valueOf(i)); return r; }
    static int sw(String s) { switch (s) { case "one": return 1; case "two": return 2; default: return 0; } }
    static String enumSwitch(Color c) { switch (c) { case RED: return "r"; case GREEN: return "g"; default: return "b"; } }
    static String groups(String s) {
        java.util.regex.Matcher mm = java.util.regex.Pattern.compile("(?<k>\\w+)=(\\w+)").matcher(s);
        return mm.matches() ? mm.group("k") + "/" + mm.group(2) : "nomatch";
    }
}
