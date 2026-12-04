package java.lang;

import java.util.Map;
import java.util.function.Supplier;

public class ThreadLocal<T> {
    public ThreadLocal() {}
    protected T initialValue() { return null; }
    public static <S> ThreadLocal<S> withInitial(Supplier<? extends S> supplier) {
        return new ThreadLocal<S>() {
            protected S initialValue() { return supplier.get(); }
        };
    }
    @SuppressWarnings("unchecked")
    public T get() {
        Map<ThreadLocal<?>, Object> m = Thread.currentThread().locals();
        if (m.containsKey(this)) return (T) m.get(this);
        T v = initialValue();
        m.put(this, v);
        return v;
    }
    public void set(T value) { Thread.currentThread().locals().put(this, value); }
    public void remove() { Thread.currentThread().locals().remove(this); }
}
