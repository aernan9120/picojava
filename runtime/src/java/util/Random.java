package java.util;

import java.util.stream.DoubleStream;
import java.util.stream.IntStream;

public class Random implements java.io.Serializable {
    private long seed;
    private double nextNextGaussian;
    private boolean haveNextNextGaussian = false;
    private static final long multiplier = 0x5DEECE66DL;
    private static final long addend = 0xBL;
    private static final long mask = (1L << 48) - 1;
    private static long seedUniquifier = 8682522807148012L;

    public Random() { this(nextUniquifier() ^ System.nanoTime()); }
    private static synchronized long nextUniquifier() { return seedUniquifier *= 1181783497276652981L; }
    public Random(long seed) { setSeed(seed); }
    public synchronized void setSeed(long seed) {
        this.seed = (seed ^ multiplier) & mask;
        haveNextNextGaussian = false;
    }
    protected synchronized int next(int bits) {
        seed = (seed * multiplier + addend) & mask;
        return (int) (seed >>> (48 - bits));
    }
    public void nextBytes(byte[] bytes) {
        for (int i = 0, len = bytes.length; i < len; )
            for (int rnd = nextInt(), n = Math.min(len - i, Integer.SIZE / Byte.SIZE); n-- > 0; rnd >>= Byte.SIZE)
                bytes[i++] = (byte) rnd;
    }
    public int nextInt() { return next(32); }
    public int nextInt(int bound) {
        if (bound <= 0) throw new IllegalArgumentException("bound must be positive");
        if ((bound & -bound) == bound) return (int) ((bound * (long) next(31)) >> 31);
        int bits, val;
        do {
            bits = next(31);
            val = bits % bound;
        } while (bits - val + (bound - 1) < 0);
        return val;
    }
    public int nextInt(int origin, int bound) {
        if (origin >= bound) throw new IllegalArgumentException("bound must be greater than origin");
        return origin + nextInt(bound - origin);
    }
    public long nextLong() { return ((long) (next(32)) << 32) + next(32); }
    public long nextLong(long bound) { return Math.floorMod(nextLong(), bound); }
    public long nextLong(long origin, long bound) { return origin + Math.floorMod(nextLong(), bound - origin); }
    public boolean nextBoolean() { return next(1) != 0; }
    public float nextFloat() { return next(24) / ((float) (1 << 24)); }
    public double nextDouble() { return (((long) (next(26)) << 27) + next(27)) * 0x1.0p-53; }
    public double nextDouble(double origin, double bound) { return origin + nextDouble() * (bound - origin); }
    public synchronized double nextGaussian() {
        if (haveNextNextGaussian) {
            haveNextNextGaussian = false;
            return nextNextGaussian;
        }
        double v1, v2, s;
        do {
            v1 = 2 * nextDouble() - 1;
            v2 = 2 * nextDouble() - 1;
            s = v1 * v1 + v2 * v2;
        } while (s >= 1 || s == 0);
        double multiplier = Math.sqrt(-2 * Math.log(s) / s);
        nextNextGaussian = v2 * multiplier;
        haveNextNextGaussian = true;
        return v1 * multiplier;
    }
    public IntStream ints(long streamSize, int origin, int bound) {
        int[] a = new int[(int) streamSize];
        for (int i = 0; i < a.length; i++) a[i] = nextInt(origin, bound);
        return IntStream.of(a);
    }
    public IntStream ints(long streamSize) {
        int[] a = new int[(int) streamSize];
        for (int i = 0; i < a.length; i++) a[i] = nextInt();
        return IntStream.of(a);
    }
    public DoubleStream doubles(long streamSize) {
        double[] a = new double[(int) streamSize];
        for (int i = 0; i < a.length; i++) a[i] = nextDouble();
        return DoubleStream.of(a);
    }
}
