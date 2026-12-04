package java.util.concurrent.atomic;

public class AtomicIntegerArray implements java.io.Serializable {
    private final int[] array;
    public AtomicIntegerArray(int length) { array = new int[length]; }
    public AtomicIntegerArray(int[] array) { this.array = array.clone(); }
    public final int length() { return array.length; }
    public final synchronized int get(int i) { return array[i]; }
    public final synchronized void set(int i, int newValue) { array[i] = newValue; }
    public final synchronized int getAndAdd(int i, int delta) { int o = array[i]; array[i] += delta; return o; }
    public final synchronized int addAndGet(int i, int delta) { return array[i] += delta; }
    public final int incrementAndGet(int i) { return addAndGet(i, 1); }
    public final int decrementAndGet(int i) { return addAndGet(i, -1); }
    public final int getAndIncrement(int i) { return getAndAdd(i, 1); }
    public final synchronized boolean compareAndSet(int i, int expect, int update) {
        if (array[i] != expect) return false;
        array[i] = update;
        return true;
    }
    public String toString() { return java.util.Arrays.toString(array); }
}
