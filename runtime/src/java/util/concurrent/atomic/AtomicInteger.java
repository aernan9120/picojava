package java.util.concurrent.atomic;

import java.util.function.IntBinaryOperator;
import java.util.function.IntUnaryOperator;

public class AtomicInteger extends Number implements java.io.Serializable {
    private volatile int value;
    public AtomicInteger(int initialValue) { value = initialValue; }
    public AtomicInteger() {}
    public final int get() { return value; }
    public final void set(int newValue) { value = newValue; }
    public final void lazySet(int newValue) { value = newValue; }
    public final synchronized int getAndSet(int newValue) { int o = value; value = newValue; return o; }
    public final synchronized boolean compareAndSet(int expect, int update) {
        if (value != expect) return false;
        value = update;
        return true;
    }
    public final boolean weakCompareAndSet(int expect, int update) { return compareAndSet(expect, update); }
    public final synchronized int getAndIncrement() { return value++; }
    public final synchronized int getAndDecrement() { return value--; }
    public final synchronized int getAndAdd(int delta) { int o = value; value += delta; return o; }
    public final synchronized int incrementAndGet() { return ++value; }
    public final synchronized int decrementAndGet() { return --value; }
    public final synchronized int addAndGet(int delta) { return value += delta; }
    public final synchronized int getAndUpdate(IntUnaryOperator f) { int o = value; value = f.applyAsInt(o); return o; }
    public final synchronized int updateAndGet(IntUnaryOperator f) { return value = f.applyAsInt(value); }
    public final synchronized int getAndAccumulate(int x, IntBinaryOperator f) { int o = value; value = f.applyAsInt(o, x); return o; }
    public final synchronized int accumulateAndGet(int x, IntBinaryOperator f) { return value = f.applyAsInt(value, x); }
    public String toString() { return Integer.toString(get()); }
    public int intValue() { return get(); }
    public long longValue() { return (long) get(); }
    public float floatValue() { return (float) get(); }
    public double doubleValue() { return (double) get(); }
    public final int getPlain() { return value; }
    public final void setPlain(int v) { value = v; }
}
