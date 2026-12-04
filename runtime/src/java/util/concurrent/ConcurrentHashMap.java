package java.util.concurrent;

import java.util.*;
import java.util.function.BiFunction;
import java.util.function.Function;

public class ConcurrentHashMap<K, V> extends HashMap<K, V> implements ConcurrentMap<K, V> {
    public ConcurrentHashMap() { super(); }
    public ConcurrentHashMap(int initialCapacity) { super(initialCapacity); }
    public ConcurrentHashMap(Map<? extends K, ? extends V> m) { super(m); }
    public synchronized V get(Object key) { return super.get(key); }
    public synchronized V put(K key, V value) {
        if (key == null || value == null) throw new NullPointerException();
        return super.put(key, value);
    }
    public synchronized V remove(Object key) { return super.remove(key); }
    public synchronized boolean containsKey(Object key) { return super.containsKey(key); }
    public synchronized V putIfAbsent(K key, V value) { return super.putIfAbsent(key, value); }
    public synchronized V computeIfAbsent(K key, Function<? super K, ? extends V> f) { return super.computeIfAbsent(key, f); }
    public synchronized V compute(K key, BiFunction<? super K, ? super V, ? extends V> f) { return super.compute(key, f); }
    public synchronized V merge(K key, V value, BiFunction<? super V, ? super V, ? extends V> f) { return super.merge(key, value, f); }
    public synchronized void clear() { super.clear(); }
    public static <K> Set<K> newKeySet() { return Collections.newSetFromMap(new ConcurrentHashMap<K, Boolean>()); }
    public long mappingCount() { return size(); }
}
