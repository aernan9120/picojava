package java.util;

public class IdentityHashMap<K, V> extends AbstractMap<K, V> implements Map<K, V>, Cloneable, java.io.Serializable {
    private static final class Key {
        final Object o;
        Key(Object o) { this.o = o; }
        public int hashCode() { return System.identityHashCode(o); }
        public boolean equals(Object x) { return x instanceof Key && ((Key) x).o == o; }
    }
    private final HashMap<Key, V> map = new HashMap<>();
    public IdentityHashMap() {}
    public IdentityHashMap(int expectedMaxSize) {}
    public IdentityHashMap(Map<? extends K, ? extends V> m) { putAll(m); }
    public int size() { return map.size(); }
    public V get(Object key) { return map.get(new Key(key)); }
    public boolean containsKey(Object key) { return map.containsKey(new Key(key)); }
    public V put(K key, V value) { return map.put(new Key(key), value); }
    public V remove(Object key) { return map.remove(new Key(key)); }
    public void clear() { map.clear(); }
    public Set<Map.Entry<K, V>> entrySet() {
        return new AbstractSet<Map.Entry<K, V>>() {
            public int size() { return map.size(); }
            public Iterator<Map.Entry<K, V>> iterator() {
                Iterator<Map.Entry<Key, V>> it = map.entrySet().iterator();
                return new Iterator<Map.Entry<K, V>>() {
                    public boolean hasNext() { return it.hasNext(); }
                    @SuppressWarnings("unchecked")
                    public Map.Entry<K, V> next() {
                        Map.Entry<Key, V> e = it.next();
                        return new Map.Entry<K, V>() {
                            public K getKey() { return (K) e.getKey().o; }
                            public V getValue() { return e.getValue(); }
                            public V setValue(V v) { return e.setValue(v); }
                        };
                    }
                    public void remove() { it.remove(); }
                };
            }
        };
    }
}
