package java.util;

/**
 * Sorted map backed by parallel sorted arrays (binary search lookups).
 * subMap/headMap/tailMap return snapshot copies rather than live views.
 */
public class TreeMap<K, V> extends AbstractMap<K, V> implements NavigableMap<K, V>, Cloneable, java.io.Serializable {
    private final Comparator<? super K> comparator;
    private Object[] keys = new Object[8];
    private Object[] vals = new Object[8];
    private int size;
    private int modCount;

    public TreeMap() { comparator = null; }
    public TreeMap(Comparator<? super K> comparator) { this.comparator = comparator; }
    public TreeMap(Map<? extends K, ? extends V> m) { comparator = null; putAll(m); }
    public TreeMap(SortedMap<K, ? extends V> m) { comparator = m.comparator(); putAll(m); }

    @SuppressWarnings("unchecked")
    private int cmp(Object a, Object b) {
        return comparator == null ? ((Comparable<Object>) a).compareTo(b) : comparator.compare((K) a, (K) b);
    }
    /* index of key, or -(insertion point) - 1 */
    private int find(Object key) {
        if (key == null && comparator == null) throw new NullPointerException();
        int lo = 0, hi = size - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            int c = cmp(keys[mid], key);
            if (c < 0) lo = mid + 1;
            else if (c > 0) hi = mid - 1;
            else return mid;
        }
        return -(lo + 1);
    }
    public int size() { return size; }
    public Comparator<? super K> comparator() { return comparator; }
    public boolean containsKey(Object key) { return find(key) >= 0; }
    public boolean containsValue(Object value) {
        for (int i = 0; i < size; i++) if (Objects.equals(value, vals[i])) return true;
        return false;
    }
    @SuppressWarnings("unchecked")
    public V get(Object key) {
        int i = find(key);
        return i >= 0 ? (V) vals[i] : null;
    }
    @SuppressWarnings("unchecked")
    public V put(K key, V value) {
        if (size == 0) cmp(key, key); /* type check, as in the JDK */
        int i = find(key);
        if (i >= 0) {
            V old = (V) vals[i];
            vals[i] = value;
            return old;
        }
        i = -i - 1;
        if (size == keys.length) {
            keys = Arrays.copyOf(keys, size * 2);
            vals = Arrays.copyOf(vals, size * 2);
        }
        System.arraycopy(keys, i, keys, i + 1, size - i);
        System.arraycopy(vals, i, vals, i + 1, size - i);
        keys[i] = key;
        vals[i] = value;
        size++;
        modCount++;
        return null;
    }
    @SuppressWarnings("unchecked")
    private V removeAt(int i) {
        V old = (V) vals[i];
        System.arraycopy(keys, i + 1, keys, i, size - i - 1);
        System.arraycopy(vals, i + 1, vals, i, size - i - 1);
        size--;
        keys[size] = null;
        vals[size] = null;
        modCount++;
        return old;
    }
    public V remove(Object key) {
        int i = find(key);
        return i >= 0 ? removeAt(i) : null;
    }
    public void clear() {
        Arrays.fill(keys, 0, size, null);
        Arrays.fill(vals, 0, size, null);
        size = 0;
        modCount++;
    }
    public void putAll(Map<? extends K, ? extends V> map) {
        for (Map.Entry<? extends K, ? extends V> e : map.entrySet()) put(e.getKey(), e.getValue());
    }

    @SuppressWarnings("unchecked")
    private Map.Entry<K, V> entryAt(int i) {
        if (i < 0 || i >= size) return null;
        return new AbstractMap.SimpleImmutableEntry<>((K) keys[i], (V) vals[i]);
    }
    @SuppressWarnings("unchecked")
    private K keyAt(int i) { return (i < 0 || i >= size) ? null : (K) keys[i]; }
    private int lowerIdx(Object k) { int i = find(k); return i >= 0 ? i - 1 : -i - 2; }
    private int floorIdx(Object k) { int i = find(k); return i >= 0 ? i : -i - 2; }
    private int ceilIdx(Object k) { int i = find(k); return i >= 0 ? i : -i - 1; }
    private int higherIdx(Object k) { int i = find(k); return i >= 0 ? i + 1 : -i - 1; }

    public Map.Entry<K, V> firstEntry() { return entryAt(0); }
    public Map.Entry<K, V> lastEntry() { return entryAt(size - 1); }
    public Map.Entry<K, V> pollFirstEntry() { Map.Entry<K, V> e = entryAt(0); if (e != null) removeAt(0); return e; }
    public Map.Entry<K, V> pollLastEntry() { Map.Entry<K, V> e = entryAt(size - 1); if (e != null) removeAt(size - 1); return e; }
    public K firstKey() { if (size == 0) throw new NoSuchElementException(); return keyAt(0); }
    public K lastKey() { if (size == 0) throw new NoSuchElementException(); return keyAt(size - 1); }
    public Map.Entry<K, V> lowerEntry(K key) { return entryAt(lowerIdx(key)); }
    public K lowerKey(K key) { return keyAt(lowerIdx(key)); }
    public Map.Entry<K, V> floorEntry(K key) { return entryAt(floorIdx(key)); }
    public K floorKey(K key) { return keyAt(floorIdx(key)); }
    public Map.Entry<K, V> ceilingEntry(K key) { return entryAt(ceilIdx(key)); }
    public K ceilingKey(K key) { return keyAt(ceilIdx(key)); }
    public Map.Entry<K, V> higherEntry(K key) { return entryAt(higherIdx(key)); }
    public K higherKey(K key) { return keyAt(higherIdx(key)); }

    @SuppressWarnings("unchecked")
    private TreeMap<K, V> range(int from, int to) {
        TreeMap<K, V> m = new TreeMap<>(comparator);
        for (int i = Math.max(from, 0); i < to && i < size; i++) m.put((K) keys[i], (V) vals[i]);
        return m;
    }
    public NavigableMap<K, V> subMap(K fromKey, boolean fromInclusive, K toKey, boolean toInclusive) {
        return range(fromInclusive ? ceilIdx(fromKey) : higherIdx(fromKey), (toInclusive ? floorIdx(toKey) : lowerIdx(toKey)) + 1);
    }
    public NavigableMap<K, V> headMap(K toKey, boolean inclusive) {
        return range(0, (inclusive ? floorIdx(toKey) : lowerIdx(toKey)) + 1);
    }
    public NavigableMap<K, V> tailMap(K fromKey, boolean inclusive) {
        return range(inclusive ? ceilIdx(fromKey) : higherIdx(fromKey), size);
    }
    public SortedMap<K, V> subMap(K fromKey, K toKey) { return subMap(fromKey, true, toKey, false); }
    public SortedMap<K, V> headMap(K toKey) { return headMap(toKey, false); }
    public SortedMap<K, V> tailMap(K fromKey) { return tailMap(fromKey, true); }
    @SuppressWarnings("unchecked")
    public NavigableMap<K, V> descendingMap() {
        TreeMap<K, V> m = new TreeMap<>(Collections.reverseOrder((Comparator<K>) comparator));
        m.putAll(this);
        return m;
    }
    public NavigableSet<K> navigableKeySet() { return new TreeSet<>(this.keySet(), comparator); }
    public NavigableSet<K> descendingKeySet() { return descendingMap().navigableKeySet(); }

    private abstract class Itr<T> implements Iterator<T> {
        int i = 0, last = -1, expected = modCount;
        public boolean hasNext() { return i < size; }
        int nextIndex() {
            if (expected != modCount) throw new ConcurrentModificationException();
            if (i >= size) throw new NoSuchElementException();
            last = i;
            return i++;
        }
        public void remove() {
            if (last < 0) throw new IllegalStateException();
            removeAt(last);
            i = last;
            last = -1;
            expected = modCount;
        }
    }
    public Set<Map.Entry<K, V>> entrySet() {
        return new AbstractSet<Map.Entry<K, V>>() {
            public int size() { return size; }
            public Iterator<Map.Entry<K, V>> iterator() {
                return new Itr<Map.Entry<K, V>>() {
                    public Map.Entry<K, V> next() {
                        final int k = nextIndex();
                        return new Map.Entry<K, V>() {
                            @SuppressWarnings("unchecked") public K getKey() { return (K) keys[k]; }
                            @SuppressWarnings("unchecked") public V getValue() { return (V) vals[k]; }
                            @SuppressWarnings("unchecked") public V setValue(V v) { V o = (V) vals[k]; vals[k] = v; return o; }
                            public boolean equals(Object o) {
                                if (!(o instanceof Map.Entry)) return false;
                                Map.Entry<?, ?> e = (Map.Entry<?, ?>) o;
                                return Objects.equals(getKey(), e.getKey()) && Objects.equals(getValue(), e.getValue());
                            }
                            public int hashCode() { return Objects.hashCode(getKey()) ^ Objects.hashCode(getValue()); }
                            public String toString() { return getKey() + "=" + getValue(); }
                        };
                    }
                };
            }
        };
    }
    public Set<K> keySet() {
        return new AbstractSet<K>() {
            public int size() { return size; }
            public boolean contains(Object o) { return containsKey(o); }
            public boolean remove(Object o) { int i = find(o); if (i < 0) return false; removeAt(i); return true; }
            public Iterator<K> iterator() {
                return new Itr<K>() {
                    @SuppressWarnings("unchecked") public K next() { return (K) keys[nextIndex()]; }
                };
            }
        };
    }
    public Collection<V> values() {
        return new AbstractCollection<V>() {
            public int size() { return size; }
            public Iterator<V> iterator() {
                return new Itr<V>() {
                    @SuppressWarnings("unchecked") public V next() { return (V) vals[nextIndex()]; }
                };
            }
        };
    }
    public Object clone() {
        TreeMap<K, V> m = new TreeMap<>(comparator);
        m.keys = Arrays.copyOf(keys, keys.length);
        m.vals = Arrays.copyOf(vals, vals.length);
        m.size = size;
        return m;
    }
}
