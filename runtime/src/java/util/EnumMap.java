package java.util;

public class EnumMap<K extends Enum<K>, V> extends AbstractMap<K, V> implements java.io.Serializable, Cloneable {
    private final Class<K> keyType;
    private final K[] keys;
    private final Object[] vals;
    private final boolean[] present;
    private int size;

    public EnumMap(Class<K> keyType) {
        this.keyType = keyType;
        keys = keyType.getEnumConstants();
        vals = new Object[keys.length];
        present = new boolean[keys.length];
    }
    public EnumMap(EnumMap<K, ? extends V> m) {
        this(m.keyType);
        putAll(m);
    }
    public int size() { return size; }
    public boolean containsKey(Object key) {
        return key instanceof Enum && ((Enum<?>) key).getDeclaringClass() == keyType && present[((Enum<?>) key).ordinal()];
    }
    @SuppressWarnings("unchecked")
    public V get(Object key) { return containsKey(key) ? (V) vals[((Enum<?>) key).ordinal()] : null; }
    @SuppressWarnings("unchecked")
    public V put(K key, V value) {
        int i = key.ordinal();
        V old = (V) vals[i];
        if (!present[i]) { present[i] = true; size++; }
        vals[i] = value;
        return old;
    }
    @SuppressWarnings("unchecked")
    public V remove(Object key) {
        if (!containsKey(key)) return null;
        int i = ((Enum<?>) key).ordinal();
        V old = (V) vals[i];
        vals[i] = null;
        present[i] = false;
        size--;
        return old;
    }
    public void clear() { Arrays.fill(vals, null); Arrays.fill(present, false); size = 0; }
    public Set<Map.Entry<K, V>> entrySet() {
        return new AbstractSet<Map.Entry<K, V>>() {
            public int size() { return size; }
            public Iterator<Map.Entry<K, V>> iterator() {
                return new Iterator<Map.Entry<K, V>>() {
                    int i = advance(0), last = -1;
                    int advance(int from) { while (from < keys.length && !present[from]) from++; return from; }
                    public boolean hasNext() { return i < keys.length; }
                    public Map.Entry<K, V> next() {
                        if (i >= keys.length) throw new NoSuchElementException();
                        last = i;
                        final int k = i;
                        i = advance(i + 1);
                        return new Map.Entry<K, V>() {
                            public K getKey() { return keys[k]; }
                            @SuppressWarnings("unchecked") public V getValue() { return (V) vals[k]; }
                            @SuppressWarnings("unchecked") public V setValue(V v) { V o = (V) vals[k]; vals[k] = v; return o; }
                            public String toString() { return keys[k] + "=" + vals[k]; }
                        };
                    }
                    public void remove() {
                        if (last < 0) throw new IllegalStateException();
                        EnumMap.this.remove(keys[last]);
                        last = -1;
                    }
                };
            }
        };
    }
    public EnumMap<K, V> clone() { return new EnumMap<>(this); }
}
