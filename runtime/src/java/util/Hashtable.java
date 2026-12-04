package java.util;

public class Hashtable<K, V> extends Dictionary<K, V> implements Map<K, V>, Cloneable, java.io.Serializable {
    private final LinkedHashMap<K, V> map;
    public Hashtable() { map = new LinkedHashMap<>(); }
    public Hashtable(int initialCapacity) { map = new LinkedHashMap<>(initialCapacity); }
    public Hashtable(int initialCapacity, float loadFactor) { map = new LinkedHashMap<>(initialCapacity, loadFactor); }
    public Hashtable(Map<? extends K, ? extends V> t) { this(); putAll(t); }
    public synchronized int size() { return map.size(); }
    public synchronized boolean isEmpty() { return map.isEmpty(); }
    public synchronized Enumeration<K> keys() { return Collections.enumeration(new ArrayList<>(map.keySet())); }
    public synchronized Enumeration<V> elements() { return Collections.enumeration(new ArrayList<>(map.values())); }
    public synchronized boolean contains(Object value) { return map.containsValue(value); }
    public boolean containsValue(Object value) { return contains(value); }
    public synchronized boolean containsKey(Object key) { return map.containsKey(key); }
    public synchronized V get(Object key) { return map.get(key); }
    public synchronized V put(K key, V value) {
        if (key == null || value == null) throw new NullPointerException();
        return map.put(key, value);
    }
    public synchronized V remove(Object key) { return map.remove(key); }
    public synchronized void putAll(Map<? extends K, ? extends V> t) { for (Map.Entry<? extends K, ? extends V> e : t.entrySet()) put(e.getKey(), e.getValue()); }
    public synchronized void clear() { map.clear(); }
    public synchronized Object clone() { return new Hashtable<>(this); }
    public synchronized String toString() { return map.toString(); }
    public Set<K> keySet() { return map.keySet(); }
    public Set<Map.Entry<K, V>> entrySet() { return map.entrySet(); }
    public Collection<V> values() { return map.values(); }
    public synchronized boolean equals(Object o) { return map.equals(o); }
    public synchronized int hashCode() { return map.hashCode(); }
    public synchronized V getOrDefault(Object key, V defaultValue) { return map.getOrDefault(key, defaultValue); }
}
