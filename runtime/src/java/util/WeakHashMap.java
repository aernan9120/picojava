package java.util;

/** Simplified: holds keys strongly. */
public class WeakHashMap<K, V> extends HashMap<K, V> {
    public WeakHashMap() { super(); }
    public WeakHashMap(int initialCapacity) { super(initialCapacity); }
    public WeakHashMap(Map<? extends K, ? extends V> m) { super(m); }
}
