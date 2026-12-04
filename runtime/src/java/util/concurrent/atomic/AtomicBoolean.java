package java.util.concurrent.atomic;

public class AtomicBoolean implements java.io.Serializable {
    private volatile boolean value;
    public AtomicBoolean(boolean initialValue) { value = initialValue; }
    public AtomicBoolean() {}
    public final boolean get() { return value; }
    public final synchronized boolean compareAndSet(boolean expect, boolean update) {
        if (value != expect) return false;
        value = update;
        return true;
    }
    public final void set(boolean newValue) { value = newValue; }
    public final void lazySet(boolean newValue) { value = newValue; }
    public final synchronized boolean getAndSet(boolean newValue) { boolean o = value; value = newValue; return o; }
    public String toString() { return Boolean.toString(get()); }
}
