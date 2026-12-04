package java.util.concurrent.atomic;

import java.util.function.BinaryOperator;
import java.util.function.UnaryOperator;

public class AtomicReference<V> implements java.io.Serializable {
    private volatile V value;
    public AtomicReference(V initialValue) { value = initialValue; }
    public AtomicReference() {}
    public final V get() { return value; }
    public final void set(V newValue) { value = newValue; }
    public final void lazySet(V newValue) { value = newValue; }
    public final synchronized boolean compareAndSet(V expect, V update) {
        if (value != expect) return false;
        value = update;
        return true;
    }
    public final synchronized V getAndSet(V newValue) { V o = value; value = newValue; return o; }
    public final synchronized V getAndUpdate(UnaryOperator<V> f) { V o = value; value = f.apply(o); return o; }
    public final synchronized V updateAndGet(UnaryOperator<V> f) { return value = f.apply(value); }
    public final synchronized V accumulateAndGet(V x, BinaryOperator<V> f) { return value = f.apply(value, x); }
    public String toString() { return String.valueOf(get()); }
}
