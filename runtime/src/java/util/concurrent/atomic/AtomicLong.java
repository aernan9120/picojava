package java.util.concurrent.atomic;

import java.util.function.LongBinaryOperator;
import java.util.function.LongUnaryOperator;

public class AtomicLong extends Number implements java.io.Serializable {
    private volatile long value;
    public AtomicLong(long initialValue) { value = initialValue; }
    public AtomicLong() {}
    public final synchronized long get() { return value; }
    public final synchronized void set(long newValue) { value = newValue; }
    public final void lazySet(long newValue) { set(newValue); }
    public final synchronized long getAndSet(long newValue) { long o = value; value = newValue; return o; }
    public final synchronized boolean compareAndSet(long expect, long update) {
        if (value != expect) return false;
        value = update;
        return true;
    }
    public final synchronized long getAndIncrement() { return value++; }
    public final synchronized long getAndDecrement() { return value--; }
    public final synchronized long getAndAdd(long delta) { long o = value; value += delta; return o; }
    public final synchronized long incrementAndGet() { return ++value; }
    public final synchronized long decrementAndGet() { return --value; }
    public final synchronized long addAndGet(long delta) { return value += delta; }
    public final synchronized long getAndUpdate(LongUnaryOperator f) { long o = value; value = f.applyAsLong(o); return o; }
    public final synchronized long updateAndGet(LongUnaryOperator f) { return value = f.applyAsLong(value); }
    public final synchronized long accumulateAndGet(long x, LongBinaryOperator f) { return value = f.applyAsLong(value, x); }
    public String toString() { return Long.toString(get()); }
    public int intValue() { return (int) get(); }
    public long longValue() { return get(); }
    public float floatValue() { return (float) get(); }
    public double doubleValue() { return (double) get(); }
}
