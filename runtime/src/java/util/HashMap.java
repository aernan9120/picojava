package java.util;

import java.util.function.BiConsumer;
import java.util.function.BiFunction;
import java.util.function.Function;

public class HashMap<K, V> extends AbstractMap<K, V> implements Map<K, V>, Cloneable, java.io.Serializable {
    static class Node<K, V> implements Map.Entry<K, V> {
        final int hash;
        final K key;
        V value;
        Node<K, V> next;
        /* insertion/access order links (used by LinkedHashMap) */
        Node<K, V> before, after;
        Node(int hash, K key, V value, Node<K, V> next) {
            this.hash = hash;
            this.key = key;
            this.value = value;
            this.next = next;
        }
        public final K getKey() { return key; }
        public final V getValue() { return value; }
        public final String toString() { return key + "=" + value; }
        public final int hashCode() { return Objects.hashCode(key) ^ Objects.hashCode(value); }
        public final V setValue(V newValue) {
            V oldValue = value;
            value = newValue;
            return oldValue;
        }
        public final boolean equals(Object o) {
            if (o == this) return true;
            if (!(o instanceof Map.Entry)) return false;
            Map.Entry<?, ?> e = (Map.Entry<?, ?>) o;
            return Objects.equals(key, e.getKey()) && Objects.equals(value, e.getValue());
        }
    }

    Node<K, V>[] table;
    int size;
    int modCount;
    int threshold;
    final float loadFactor;
    /* linked list of all nodes in insertion order */
    Node<K, V> head, tail;

    static int hash(Object key) {
        int h;
        return (key == null) ? 0 : (h = key.hashCode()) ^ (h >>> 16);
    }

    public HashMap(int initialCapacity, float loadFactor) {
        if (initialCapacity < 0) throw new IllegalArgumentException("Illegal initial capacity: " + initialCapacity);
        if (loadFactor <= 0 || Float.isNaN(loadFactor)) throw new IllegalArgumentException("Illegal load factor: " + loadFactor);
        this.loadFactor = loadFactor;
        int cap = 1;
        while (cap < initialCapacity) cap <<= 1;
        this.threshold = cap;
    }
    public HashMap(int initialCapacity) { this(initialCapacity, 0.75f); }
    public HashMap() { this(16, 0.75f); }
    public HashMap(Map<? extends K, ? extends V> m) {
        this(Math.max((int) (m.size() / 0.75f) + 1, 16), 0.75f);
        putAll(m);
    }

    public int size() { return size; }
    public boolean isEmpty() { return size == 0; }

    final Node<K, V> getNode(Object key) {
        Node<K, V>[] tab = table;
        if (tab == null) return null;
        int h = hash(key);
        for (Node<K, V> e = tab[h & (tab.length - 1)]; e != null; e = e.next) {
            Object k;
            if (e.hash == h && ((k = e.key) == key || (key != null && key.equals(k)))) return e;
        }
        return null;
    }
    public V get(Object key) {
        Node<K, V> e = getNode(key);
        if (e == null) return null;
        afterNodeAccess(e);
        return e.value;
    }
    public boolean containsKey(Object key) { return getNode(key) != null; }
    public V put(K key, V value) { return putVal(hash(key), key, value, false); }

    @SuppressWarnings("unchecked")
    private void resize() {
        Node<K, V>[] old = table;
        int newCap = old == null ? Math.max(threshold, 16) : old.length * 2;
        Node<K, V>[] nt = (Node<K, V>[]) new Node[newCap];
        if (old != null) {
            for (Node<K, V> e : old) {
                while (e != null) {
                    Node<K, V> next = e.next;
                    int idx = e.hash & (newCap - 1);
                    e.next = nt[idx];
                    nt[idx] = e;
                    e = next;
                }
            }
        }
        table = nt;
        threshold = (int) (newCap * loadFactor);
    }

    final V putVal(int hash, K key, V value, boolean onlyIfAbsent) {
        if (table == null) resize();
        int idx = hash & (table.length - 1);
        for (Node<K, V> e = table[idx]; e != null; e = e.next) {
            Object k;
            if (e.hash == hash && ((k = e.key) == key || (key != null && key.equals(k)))) {
                V oldValue = e.value;
                if (!onlyIfAbsent || oldValue == null) e.value = value;
                afterNodeAccess(e);
                return oldValue;
            }
        }
        Node<K, V> n = new Node<>(hash, key, value, table[idx]);
        table[idx] = n;
        /* link at tail */
        n.before = tail;
        if (tail == null) head = n; else tail.after = n;
        tail = n;
        modCount++;
        if (++size > threshold) resize();
        afterNodeInsertion();
        return null;
    }

    void afterNodeAccess(Node<K, V> e) {}
    void afterNodeInsertion() {}

    final Node<K, V> removeNode(Object key) {
        Node<K, V>[] tab = table;
        if (tab == null) return null;
        int h = hash(key);
        int idx = h & (tab.length - 1);
        Node<K, V> prev = null;
        for (Node<K, V> e = tab[idx]; e != null; prev = e, e = e.next) {
            Object k;
            if (e.hash == h && ((k = e.key) == key || (key != null && key.equals(k)))) {
                if (prev == null) tab[idx] = e.next; else prev.next = e.next;
                unlinkOrder(e);
                size--;
                modCount++;
                return e;
            }
        }
        return null;
    }
    final void unlinkOrder(Node<K, V> e) {
        if (e.before == null) head = e.after; else e.before.after = e.after;
        if (e.after == null) tail = e.before; else e.after.before = e.before;
        e.before = e.after = null;
    }
    final void moveToEnd(Node<K, V> e) {
        if (tail == e) return;
        unlinkOrder(e);
        e.before = tail;
        if (tail == null) head = e; else tail.after = e;
        tail = e;
    }

    public V remove(Object key) {
        Node<K, V> e = removeNode(key);
        return e == null ? null : e.value;
    }
    public void putAll(Map<? extends K, ? extends V> m) {
        for (Map.Entry<? extends K, ? extends V> e : m.entrySet()) putVal(hash(e.getKey()), e.getKey(), e.getValue(), false);
    }
    public void clear() {
        if (table != null && size > 0) {
            for (int i = 0; i < table.length; i++) table[i] = null;
        }
        head = tail = null;
        size = 0;
        modCount++;
    }
    public boolean containsValue(Object value) {
        for (Node<K, V> e = head; e != null; e = e.after) if (Objects.equals(value, e.value)) return true;
        return false;
    }

    /* iteration order: HashMap iterates in insertion order too (allowed by spec) */
    abstract class HashIterator {
        Node<K, V> next, current;
        int expectedModCount;
        HashIterator() {
            expectedModCount = modCount;
            next = head;
        }
        public final boolean hasNext() { return next != null; }
        final Node<K, V> nextNode() {
            if (modCount != expectedModCount) throw new ConcurrentModificationException();
            Node<K, V> e = next;
            if (e == null) throw new NoSuchElementException();
            current = e;
            next = e.after;
            return e;
        }
        public final void remove() {
            Node<K, V> p = current;
            if (p == null) throw new IllegalStateException();
            if (modCount != expectedModCount) throw new ConcurrentModificationException();
            current = null;
            removeNode(p.key);
            expectedModCount = modCount;
        }
    }
    final class KeyIterator extends HashIterator implements Iterator<K> { public final K next() { return nextNode().key; } }
    final class ValueIterator extends HashIterator implements Iterator<V> { public final V next() { return nextNode().value; } }
    final class EntryIterator extends HashIterator implements Iterator<Map.Entry<K, V>> { public final Map.Entry<K, V> next() { return nextNode(); } }

    public Set<K> keySet() {
        return new AbstractSet<K>() {
            public int size() { return size; }
            public void clear() { HashMap.this.clear(); }
            public Iterator<K> iterator() { return new KeyIterator(); }
            public boolean contains(Object o) { return containsKey(o); }
            public boolean remove(Object key) { return removeNode(key) != null; }
        };
    }
    public Collection<V> values() {
        return new AbstractCollection<V>() {
            public int size() { return size; }
            public void clear() { HashMap.this.clear(); }
            public Iterator<V> iterator() { return new ValueIterator(); }
            public boolean contains(Object o) { return containsValue(o); }
        };
    }
    public Set<Map.Entry<K, V>> entrySet() {
        return new AbstractSet<Map.Entry<K, V>>() {
            public int size() { return size; }
            public void clear() { HashMap.this.clear(); }
            public Iterator<Map.Entry<K, V>> iterator() { return new EntryIterator(); }
            public boolean contains(Object o) {
                if (!(o instanceof Map.Entry)) return false;
                Map.Entry<?, ?> e = (Map.Entry<?, ?>) o;
                Node<K, V> candidate = getNode(e.getKey());
                return candidate != null && candidate.equals(e);
            }
            public boolean remove(Object o) {
                if (contains(o)) return removeNode(((Map.Entry<?, ?>) o).getKey()) != null;
                return false;
            }
        };
    }

    public V getOrDefault(Object key, V defaultValue) {
        Node<K, V> e = getNode(key);
        return e == null ? defaultValue : e.value;
    }
    public V putIfAbsent(K key, V value) { return putVal(hash(key), key, value, true); }
    public V computeIfAbsent(K key, Function<? super K, ? extends V> mappingFunction) {
        Node<K, V> e = getNode(key);
        if (e != null && e.value != null) {
            afterNodeAccess(e);
            return e.value;
        }
        V v = mappingFunction.apply(key);
        if (v != null) put(key, v);
        return v;
    }
    public void forEach(BiConsumer<? super K, ? super V> action) {
        int mc = modCount;
        for (Node<K, V> e = head; e != null; e = e.after) {
            action.accept(e.key, e.value);
            if (modCount != mc) throw new ConcurrentModificationException();
        }
    }
    public void replaceAll(BiFunction<? super K, ? super V, ? extends V> function) {
        for (Node<K, V> e = head; e != null; e = e.after) e.value = function.apply(e.key, e.value);
    }
    @SuppressWarnings("unchecked")
    public Object clone() {
        HashMap<K, V> m = this instanceof LinkedHashMap ? new LinkedHashMap<>(this) : new HashMap<>(this);
        return m;
    }
}
