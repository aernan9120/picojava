package java.util;

import java.util.function.IntFunction;
import java.util.function.IntToDoubleFunction;
import java.util.function.IntToLongFunction;
import java.util.function.IntUnaryOperator;
import java.util.stream.DoubleStream;
import java.util.stream.IntStream;
import java.util.stream.LongStream;
import java.util.stream.Stream;

public class Arrays {
    private Arrays() {}

    private static void rangeCheck(int length, int from, int to) {
        if (from > to) throw new IllegalArgumentException("fromIndex(" + from + ") > toIndex(" + to + ")");
        if (from < 0) throw new ArrayIndexOutOfBoundsException(from);
        if (to > length) throw new ArrayIndexOutOfBoundsException(to);
    }

    /* ---- sorting: dual-pivot style quicksort for primitives, merge sort for objects ---- */
    public static void sort(int[] a) { sort(a, 0, a.length); }
    public static void sort(int[] a, int from, int to) { rangeCheck(a.length, from, to); qsort(a, from, to - 1); }
    private static void qsort(int[] a, int lo, int hi) {
        while (hi - lo > 16) {
            int mid = (lo + hi) >>> 1;
            int p = med3(a[lo], a[mid], a[hi]);
            int i = lo, j = hi;
            while (i <= j) {
                while (a[i] < p) i++;
                while (a[j] > p) j--;
                if (i <= j) { int t = a[i]; a[i] = a[j]; a[j] = t; i++; j--; }
            }
            if (j - lo < hi - i) { qsort(a, lo, j); lo = i; } else { qsort(a, i, hi); hi = j; }
        }
        for (int i = lo + 1; i <= hi; i++) {
            int v = a[i], j = i - 1;
            while (j >= lo && a[j] > v) { a[j + 1] = a[j]; j--; }
            a[j + 1] = v;
        }
    }
    private static int med3(int a, int b, int c) { return a < b ? (b < c ? b : (a < c ? c : a)) : (a < c ? a : (b < c ? c : b)); }
    public static void sort(long[] a) { sort(a, 0, a.length); }
    public static void sort(long[] a, int from, int to) {
        rangeCheck(a.length, from, to);
        for (int i = from + 1; i < to; i++) {
            long v = a[i];
            int lo = from, hi = i;
            while (lo < hi) { int m = (lo + hi) >>> 1; if (a[m] > v) hi = m; else lo = m + 1; }
            System.arraycopy(a, lo, a, lo + 1, i - lo);
            a[lo] = v;
        }
    }
    public static void sort(short[] a) {
        int[] t = new int[a.length];
        for (int i = 0; i < a.length; i++) t[i] = a[i];
        sort(t);
        for (int i = 0; i < a.length; i++) a[i] = (short) t[i];
    }
    public static void sort(char[] a) { sort(a, 0, a.length); }
    public static void sort(char[] a, int from, int to) {
        rangeCheck(a.length, from, to);
        int[] t = new int[to - from];
        for (int i = 0; i < t.length; i++) t[i] = a[from + i];
        sort(t);
        for (int i = 0; i < t.length; i++) a[from + i] = (char) t[i];
    }
    public static void sort(byte[] a) {
        int[] t = new int[a.length];
        for (int i = 0; i < a.length; i++) t[i] = a[i];
        sort(t);
        for (int i = 0; i < a.length; i++) a[i] = (byte) t[i];
    }
    public static void sort(double[] a) { sort(a, 0, a.length); }
    public static void sort(double[] a, int from, int to) {
        rangeCheck(a.length, from, to);
        for (int i = from + 1; i < to; i++) {
            double v = a[i];
            int lo = from, hi = i;
            while (lo < hi) { int m = (lo + hi) >>> 1; if (Double.compare(a[m], v) > 0) hi = m; else lo = m + 1; }
            System.arraycopy(a, lo, a, lo + 1, i - lo);
            a[lo] = v;
        }
    }
    public static void sort(float[] a) {
        double[] t = new double[a.length];
        for (int i = 0; i < a.length; i++) t[i] = a[i];
        sort(t);
        for (int i = 0; i < a.length; i++) a[i] = (float) t[i];
    }
    public static void sort(Object[] a) { sort(a, 0, a.length, null); }
    public static void sort(Object[] a, int from, int to) { sort(a, from, to, null); }
    public static <T> void sort(T[] a, Comparator<? super T> c) { sort(a, 0, a.length, c); }
    @SuppressWarnings({"unchecked", "rawtypes"})
    public static <T> void sort(T[] a, int from, int to, Comparator<? super T> c) {
        rangeCheck(a.length, from, to);
        if (c == null) c = Collections.NATURAL;
        Object[] aux = new Object[to - from];
        System.arraycopy(a, from, aux, 0, to - from);
        mergeSort(aux, a, from, to, -from, (Comparator) c);
    }
    @SuppressWarnings({"unchecked", "rawtypes"})
    private static void mergeSort(Object[] src, Object[] dest, int low, int high, int off, Comparator c) {
        int length = high - low;
        if (length < 7) {
            for (int i = low; i < high; i++)
                for (int j = i; j > low && c.compare(dest[j - 1], dest[j]) > 0; j--) {
                    Object t = dest[j]; dest[j] = dest[j - 1]; dest[j - 1] = t;
                }
            return;
        }
        int destLow = low, destHigh = high;
        low += off;
        high += off;
        int mid = (low + high) >>> 1;
        mergeSort(dest, src, low, mid, -off, c);
        mergeSort(dest, src, mid, high, -off, c);
        if (c.compare(src[mid - 1], src[mid]) <= 0) {
            System.arraycopy(src, low, dest, destLow, length);
            return;
        }
        for (int i = destLow, p = low, q = mid; i < destHigh; i++) {
            if (q >= high || p < mid && c.compare(src[p], src[q]) <= 0) dest[i] = src[p++];
            else dest[i] = src[q++];
        }
    }
    public static <T> void parallelSort(T[] a, Comparator<? super T> c) { sort(a, c); }
    public static void parallelSort(int[] a) { sort(a); }

    /* ---- searching ---- */
    public static int binarySearch(int[] a, int key) { return binarySearch(a, 0, a.length, key); }
    public static int binarySearch(int[] a, int from, int to, int key) {
        int low = from, high = to - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            if (a[mid] < key) low = mid + 1; else if (a[mid] > key) high = mid - 1; else return mid;
        }
        return -(low + 1);
    }
    public static int binarySearch(long[] a, long key) {
        int low = 0, high = a.length - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            if (a[mid] < key) low = mid + 1; else if (a[mid] > key) high = mid - 1; else return mid;
        }
        return -(low + 1);
    }
    public static int binarySearch(char[] a, char key) {
        int low = 0, high = a.length - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            if (a[mid] < key) low = mid + 1; else if (a[mid] > key) high = mid - 1; else return mid;
        }
        return -(low + 1);
    }
    public static int binarySearch(double[] a, double key) {
        int low = 0, high = a.length - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            int c = Double.compare(a[mid], key);
            if (c < 0) low = mid + 1; else if (c > 0) high = mid - 1; else return mid;
        }
        return -(low + 1);
    }
    public static int binarySearch(Object[] a, Object key) { return binarySearch(a, key, null); }
    @SuppressWarnings({"unchecked", "rawtypes"})
    public static <T> int binarySearch(T[] a, T key, Comparator<? super T> c) {
        if (c == null) c = Collections.NATURAL;
        int low = 0, high = a.length - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            int cmp = c.compare(a[mid], key);
            if (cmp < 0) low = mid + 1; else if (cmp > 0) high = mid - 1; else return mid;
        }
        return -(low + 1);
    }

    /* ---- equality / hashing / printing ---- */
    public static boolean equals(int[] a, int[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (a[i] != b[i]) return false;
        return true;
    }
    public static boolean equals(long[] a, long[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (a[i] != b[i]) return false;
        return true;
    }
    public static boolean equals(short[] a, short[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (a[i] != b[i]) return false;
        return true;
    }
    public static boolean equals(char[] a, char[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (a[i] != b[i]) return false;
        return true;
    }
    public static boolean equals(byte[] a, byte[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (a[i] != b[i]) return false;
        return true;
    }
    public static boolean equals(boolean[] a, boolean[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (a[i] != b[i]) return false;
        return true;
    }
    public static boolean equals(double[] a, double[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (Double.doubleToLongBits(a[i]) != Double.doubleToLongBits(b[i])) return false;
        return true;
    }
    public static boolean equals(float[] a, float[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (Float.floatToIntBits(a[i]) != Float.floatToIntBits(b[i])) return false;
        return true;
    }
    public static boolean equals(Object[] a, Object[] b) {
        if (a == b) return true;
        if (a == null || b == null || a.length != b.length) return false;
        for (int i = 0; i < a.length; i++) if (!Objects.equals(a[i], b[i])) return false;
        return true;
    }
    public static boolean deepEquals(Object[] a1, Object[] a2) {
        if (a1 == a2) return true;
        if (a1 == null || a2 == null || a1.length != a2.length) return false;
        for (int i = 0; i < a1.length; i++) if (!Objects.deepEquals(a1[i], a2[i])) return false;
        return true;
    }
    public static int hashCode(int[] a) {
        if (a == null) return 0;
        int result = 1;
        for (int e : a) result = 31 * result + e;
        return result;
    }
    public static int hashCode(long[] a) {
        if (a == null) return 0;
        int result = 1;
        for (long e : a) result = 31 * result + Long.hashCode(e);
        return result;
    }
    public static int hashCode(char[] a) {
        if (a == null) return 0;
        int result = 1;
        for (char e : a) result = 31 * result + e;
        return result;
    }
    public static int hashCode(byte[] a) {
        if (a == null) return 0;
        int result = 1;
        for (byte e : a) result = 31 * result + e;
        return result;
    }
    public static int hashCode(double[] a) {
        if (a == null) return 0;
        int result = 1;
        for (double e : a) result = 31 * result + Double.hashCode(e);
        return result;
    }
    public static int hashCode(Object[] a) {
        if (a == null) return 0;
        int result = 1;
        for (Object e : a) result = 31 * result + (e == null ? 0 : e.hashCode());
        return result;
    }
    public static int deepHashCode(Object[] a) {
        if (a == null) return 0;
        int result = 1;
        for (Object e : a) {
            int h = 0;
            if (e instanceof Object[]) h = deepHashCode((Object[]) e);
            else if (e instanceof int[]) h = hashCode((int[]) e);
            else if (e != null) h = e.hashCode();
            result = 31 * result + h;
        }
        return result;
    }
    public static String toString(int[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(long[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(short[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(char[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(byte[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(boolean[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(float[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(double[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(a[i]); }
        return b.append(']').toString();
    }
    public static String toString(Object[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) { if (i > 0) b.append(", "); b.append(String.valueOf(a[i])); }
        return b.append(']').toString();
    }
    public static String deepToString(Object[] a) {
        if (a == null) return "null";
        StringBuilder b = new StringBuilder("[");
        for (int i = 0; i < a.length; i++) {
            if (i > 0) b.append(", ");
            Object e = a[i];
            if (e instanceof Object[]) b.append(e == a ? "[...]" : deepToString((Object[]) e));
            else if (e instanceof int[]) b.append(toString((int[]) e));
            else if (e instanceof long[]) b.append(toString((long[]) e));
            else if (e instanceof double[]) b.append(toString((double[]) e));
            else if (e instanceof char[]) b.append(toString((char[]) e));
            else if (e instanceof byte[]) b.append(toString((byte[]) e));
            else if (e instanceof boolean[]) b.append(toString((boolean[]) e));
            else if (e instanceof float[]) b.append(toString((float[]) e));
            else if (e instanceof short[]) b.append(toString((short[]) e));
            else b.append(String.valueOf(e));
        }
        return b.append(']').toString();
    }

    /* ---- fill / copy ---- */
    public static void fill(int[] a, int val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(int[] a, int from, int to, int val) { rangeCheck(a.length, from, to); for (int i = from; i < to; i++) a[i] = val; }
    public static void fill(long[] a, long val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(short[] a, short val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(short[] a, int from, int to, short val) { rangeCheck(a.length, from, to); for (int i = from; i < to; i++) a[i] = val; }
    public static void fill(char[] a, char val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(char[] a, int from, int to, char val) { rangeCheck(a.length, from, to); for (int i = from; i < to; i++) a[i] = val; }
    public static void fill(byte[] a, byte val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(byte[] a, int from, int to, byte val) { rangeCheck(a.length, from, to); for (int i = from; i < to; i++) a[i] = val; }
    public static void fill(boolean[] a, boolean val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(boolean[] a, int from, int to, boolean val) { rangeCheck(a.length, from, to); for (int i = from; i < to; i++) a[i] = val; }
    public static void fill(double[] a, double val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(float[] a, float val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(Object[] a, Object val) { for (int i = 0; i < a.length; i++) a[i] = val; }
    public static void fill(Object[] a, int from, int to, Object val) { rangeCheck(a.length, from, to); for (int i = from; i < to; i++) a[i] = val; }

    @SuppressWarnings("unchecked")
    public static <T> T[] copyOf(T[] original, int newLength) { return (T[]) copyOf(original, newLength, original.getClass()); }
    @SuppressWarnings("unchecked")
    public static <T, U> T[] copyOf(U[] original, int newLength, Class<? extends T[]> newType) {
        T[] copy = ((Object) newType == (Object) Object[].class) ? (T[]) new Object[newLength]
            : (T[]) java.lang.reflect.Array.newInstance(newType.getComponentType(), newLength);
        System.arraycopy(original, 0, copy, 0, Math.min(original.length, newLength));
        return copy;
    }
    public static int[] copyOf(int[] o, int n) { int[] c = new int[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    public static long[] copyOf(long[] o, int n) { long[] c = new long[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    public static short[] copyOf(short[] o, int n) { short[] c = new short[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    public static char[] copyOf(char[] o, int n) { char[] c = new char[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    public static byte[] copyOf(byte[] o, int n) { byte[] c = new byte[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    public static boolean[] copyOf(boolean[] o, int n) { boolean[] c = new boolean[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    public static double[] copyOf(double[] o, int n) { double[] c = new double[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    public static float[] copyOf(float[] o, int n) { float[] c = new float[n]; System.arraycopy(o, 0, c, 0, Math.min(o.length, n)); return c; }
    @SuppressWarnings("unchecked")
    public static <T> T[] copyOfRange(T[] original, int from, int to) {
        int newLength = to - from;
        if (newLength < 0) throw new IllegalArgumentException(from + " > " + to);
        T[] copy = (T[]) java.lang.reflect.Array.newInstance(original.getClass().getComponentType(), newLength);
        System.arraycopy(original, from, copy, 0, Math.min(original.length - from, newLength));
        return copy;
    }
    public static int[] copyOfRange(int[] o, int from, int to) { int[] c = new int[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }
    public static long[] copyOfRange(long[] o, int from, int to) { long[] c = new long[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }
    public static char[] copyOfRange(char[] o, int from, int to) { char[] c = new char[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }
    public static byte[] copyOfRange(byte[] o, int from, int to) { byte[] c = new byte[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }
    public static short[] copyOfRange(short[] o, int from, int to) { short[] c = new short[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }
    public static double[] copyOfRange(double[] o, int from, int to) { double[] c = new double[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }
    public static float[] copyOfRange(float[] o, int from, int to) { float[] c = new float[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }
    public static boolean[] copyOfRange(boolean[] o, int from, int to) { boolean[] c = new boolean[to - from]; System.arraycopy(o, from, c, 0, Math.min(o.length - from, to - from)); return c; }

    public static void setAll(int[] array, IntUnaryOperator generator) { for (int i = 0; i < array.length; i++) array[i] = generator.applyAsInt(i); }
    public static void setAll(long[] array, IntToLongFunction generator) { for (int i = 0; i < array.length; i++) array[i] = generator.applyAsLong(i); }
    public static void setAll(double[] array, IntToDoubleFunction generator) { for (int i = 0; i < array.length; i++) array[i] = generator.applyAsDouble(i); }
    public static <T> void setAll(T[] array, IntFunction<? extends T> generator) { for (int i = 0; i < array.length; i++) array[i] = generator.apply(i); }

    @SafeVarargs
    public static <T> List<T> asList(T... a) { return new ArrayAsList<>(a); }

    private static class ArrayAsList<E> extends AbstractList<E> implements RandomAccess, java.io.Serializable {
        private final E[] a;
        ArrayAsList(E[] array) { a = Objects.requireNonNull(array); }
        public int size() { return a.length; }
        public Object[] toArray() { return Arrays.copyOf(a, a.length, Object[].class); }
        public E get(int index) { return a[index]; }
        public E set(int index, E element) { E oldValue = a[index]; a[index] = element; return oldValue; }
        public int indexOf(Object o) {
            for (int i = 0; i < a.length; i++) if (Objects.equals(o, a[i])) return i;
            return -1;
        }
        public boolean contains(Object o) { return indexOf(o) >= 0; }
        public void sort(Comparator<? super E> c) { Arrays.sort(a, c); }
    }

    public static <T> Stream<T> stream(T[] array) { return Stream.of(array); }
    public static <T> Stream<T> stream(T[] array, int from, int to) { return Stream.of(copyOfRange(array, from, to)); }
    public static IntStream stream(int[] array) { return IntStream.of(array); }
    public static IntStream stream(int[] array, int from, int to) { return IntStream.of(copyOfRange(array, from, to)); }
    public static LongStream stream(long[] array) { return LongStream.of(array); }
    public static DoubleStream stream(double[] array) { return DoubleStream.of(array); }

    public static int mismatch(int[] a, int[] b) {
        int n = Math.min(a.length, b.length);
        for (int i = 0; i < n; i++) if (a[i] != b[i]) return i;
        return a.length == b.length ? -1 : n;
    }
    public static int compare(int[] a, int[] b) {
        int n = Math.min(a.length, b.length);
        for (int i = 0; i < n; i++) if (a[i] != b[i]) return Integer.compare(a[i], b[i]);
        return a.length - b.length;
    }
}
