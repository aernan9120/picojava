package java.util;

import java.util.function.Consumer;

public class Collections {
    private Collections() {}

    @SuppressWarnings({"rawtypes", "unchecked"})
    static final Comparator NATURAL = new Comparator() {
        public int compare(Object a, Object b) { return ((Comparable) a).compareTo(b); }
    };
    @SuppressWarnings({"rawtypes", "unchecked"})
    private static final Comparator REVERSE = new Comparator() {
        public int compare(Object a, Object b) { return ((Comparable) b).compareTo(a); }
    };

    @SuppressWarnings("rawtypes")
    public static final List EMPTY_LIST = unmodifiableList(new ArrayList<>(0));
    @SuppressWarnings("rawtypes")
    public static final Set EMPTY_SET = unmodifiableSet(new HashSet<>(0));
    @SuppressWarnings("rawtypes")
    public static final Map EMPTY_MAP = unmodifiableMap(new HashMap<>(0));

    public static <T extends Comparable<? super T>> void sort(List<T> list) { list.sort(null); }
    public static <T> void sort(List<T> list, Comparator<? super T> c) { list.sort(c); }

    @SuppressWarnings("unchecked")
    public static <T> int binarySearch(List<? extends Comparable<? super T>> list, T key) {
        int low = 0, high = list.size() - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            int cmp = list.get(mid).compareTo(key);
            if (cmp < 0) low = mid + 1;
            else if (cmp > 0) high = mid - 1;
            else return mid;
        }
        return -(low + 1);
    }
    @SuppressWarnings("unchecked")
    public static <T> int binarySearch(List<? extends T> list, T key, Comparator<? super T> c) {
        if (c == null) return binarySearch((List<? extends Comparable<? super T>>) list, key);
        int low = 0, high = list.size() - 1;
        while (low <= high) {
            int mid = (low + high) >>> 1;
            int cmp = c.compare(list.get(mid), key);
            if (cmp < 0) low = mid + 1;
            else if (cmp > 0) high = mid - 1;
            else return mid;
        }
        return -(low + 1);
    }
    @SuppressWarnings({"rawtypes", "unchecked"})
    public static void reverse(List<?> list) {
        List l = list;
        for (int i = 0, mid = l.size() >> 1, j = l.size() - 1; i < mid; i++, j--) l.set(i, l.set(j, l.get(i)));
    }
    public static void shuffle(List<?> list) { shuffle(list, new Random()); }
    @SuppressWarnings({"rawtypes", "unchecked"})
    public static void shuffle(List<?> list, Random rnd) {
        List l = list;
        for (int i = l.size(); i > 1; i--) l.set(i - 1, l.set(rnd.nextInt(i), l.get(i - 1)));
    }
    @SuppressWarnings({"rawtypes", "unchecked"})
    public static void swap(List<?> list, int i, int j) {
        final List l = list;
        l.set(i, l.set(j, l.get(i)));
    }
    public static <T> void fill(List<? super T> list, T obj) {
        for (int i = 0; i < list.size(); i++) list.set(i, obj);
    }
    public static <T> void copy(List<? super T> dest, List<? extends T> src) {
        if (src.size() > dest.size()) throw new IndexOutOfBoundsException("Source does not fit in dest");
        for (int i = 0; i < src.size(); i++) dest.set(i, src.get(i));
    }
    public static <T extends Object & Comparable<? super T>> T min(Collection<? extends T> coll) {
        Iterator<? extends T> i = coll.iterator();
        T candidate = i.next();
        while (i.hasNext()) {
            T next = i.next();
            if (next.compareTo(candidate) < 0) candidate = next;
        }
        return candidate;
    }
    @SuppressWarnings("unchecked")
    public static <T> T min(Collection<? extends T> coll, Comparator<? super T> comp) {
        if (comp == null) comp = NATURAL;
        Iterator<? extends T> i = coll.iterator();
        T candidate = i.next();
        while (i.hasNext()) {
            T next = i.next();
            if (comp.compare(next, candidate) < 0) candidate = next;
        }
        return candidate;
    }
    public static <T extends Object & Comparable<? super T>> T max(Collection<? extends T> coll) {
        Iterator<? extends T> i = coll.iterator();
        T candidate = i.next();
        while (i.hasNext()) {
            T next = i.next();
            if (next.compareTo(candidate) > 0) candidate = next;
        }
        return candidate;
    }
    @SuppressWarnings("unchecked")
    public static <T> T max(Collection<? extends T> coll, Comparator<? super T> comp) {
        if (comp == null) comp = NATURAL;
        Iterator<? extends T> i = coll.iterator();
        T candidate = i.next();
        while (i.hasNext()) {
            T next = i.next();
            if (comp.compare(next, candidate) > 0) candidate = next;
        }
        return candidate;
    }
    public static void rotate(List<?> list, int distance) {
        int size = list.size();
        if (size == 0) return;
        distance = ((distance % size) + size) % size;
        if (distance == 0) return;
        reverse(list.subList(0, size - distance));
        reverse(list.subList(size - distance, size));
        reverse(list);
    }
    public static <T> boolean replaceAll(List<T> list, T oldVal, T newVal) {
        boolean result = false;
        for (int i = 0; i < list.size(); i++) {
            if (Objects.equals(list.get(i), oldVal)) {
                list.set(i, newVal);
                result = true;
            }
        }
        return result;
    }
    public static int indexOfSubList(List<?> source, List<?> target) {
        int n = source.size() - target.size();
        outer:
        for (int i = 0; i <= n; i++) {
            for (int j = 0; j < target.size(); j++) if (!Objects.equals(source.get(i + j), target.get(j))) continue outer;
            return i;
        }
        return -1;
    }
    public static int frequency(Collection<?> c, Object o) {
        int result = 0;
        for (Object e : c) if (Objects.equals(o, e)) result++;
        return result;
    }
    public static boolean disjoint(Collection<?> c1, Collection<?> c2) {
        for (Object e : c1) if (c2.contains(e)) return false;
        return true;
    }
    @SafeVarargs
    public static <T> boolean addAll(Collection<? super T> c, T... elements) {
        boolean result = false;
        for (T element : elements) result |= c.add(element);
        return result;
    }
    @SuppressWarnings("unchecked")
    public static <T> Comparator<T> reverseOrder() { return (Comparator<T>) REVERSE; }
    @SuppressWarnings("unchecked")
    public static <T> Comparator<T> reverseOrder(Comparator<T> cmp) {
        if (cmp == null) return (Comparator<T>) REVERSE;
        return (a, b) -> cmp.compare(b, a);
    }
    public static <T> Enumeration<T> enumeration(final Collection<T> c) {
        return new Enumeration<T>() {
            private final Iterator<T> i = c.iterator();
            public boolean hasMoreElements() { return i.hasNext(); }
            public T nextElement() { return i.next(); }
        };
    }
    public static <T> ArrayList<T> list(Enumeration<T> e) {
        ArrayList<T> l = new ArrayList<>();
        while (e.hasMoreElements()) l.add(e.nextElement());
        return l;
    }
    public static <T> Iterator<T> emptyIterator() { return Collections.<T>emptyList().iterator(); }
    @SuppressWarnings("unchecked")
    public static <T> List<T> emptyList() { return (List<T>) EMPTY_LIST; }
    @SuppressWarnings("unchecked")
    public static <T> Set<T> emptySet() { return (Set<T>) EMPTY_SET; }
    @SuppressWarnings("unchecked")
    public static <K, V> Map<K, V> emptyMap() { return (Map<K, V>) EMPTY_MAP; }
    public static <T> List<T> singletonList(T o) {
        List<T> l = new ArrayList<>(1);
        l.add(o);
        return unmodifiableList(l);
    }
    public static <T> Set<T> singleton(T o) {
        Set<T> s = new HashSet<>(2);
        s.add(o);
        return unmodifiableSet(s);
    }
    public static <K, V> Map<K, V> singletonMap(K key, V value) {
        Map<K, V> m = new HashMap<>(2);
        m.put(key, value);
        return unmodifiableMap(m);
    }
    public static <T> List<T> nCopies(int n, T o) {
        if (n < 0) throw new IllegalArgumentException("List length = " + n);
        List<T> l = new ArrayList<>(n);
        for (int i = 0; i < n; i++) l.add(o);
        return unmodifiableList(l);
    }

    /* ---- unmodifiable wrappers ---- */
    static class UnmodifiableCollection<E> implements Collection<E>, java.io.Serializable {
        final Collection<? extends E> c;
        UnmodifiableCollection(Collection<? extends E> c) { this.c = Objects.requireNonNull(c); }
        public int size() { return c.size(); }
        public boolean isEmpty() { return c.isEmpty(); }
        public boolean contains(Object o) { return c.contains(o); }
        public Object[] toArray() { return c.toArray(); }
        public <T> T[] toArray(T[] a) { return c.toArray(a); }
        public String toString() { return c.toString(); }
        public Iterator<E> iterator() {
            return new Iterator<E>() {
                private final Iterator<? extends E> i = c.iterator();
                public boolean hasNext() { return i.hasNext(); }
                public E next() { return i.next(); }
            };
        }
        public boolean add(E e) { throw new UnsupportedOperationException(); }
        public boolean remove(Object o) { throw new UnsupportedOperationException(); }
        public boolean containsAll(Collection<?> coll) { return c.containsAll(coll); }
        public boolean addAll(Collection<? extends E> coll) { throw new UnsupportedOperationException(); }
        public boolean removeAll(Collection<?> coll) { throw new UnsupportedOperationException(); }
        public boolean retainAll(Collection<?> coll) { throw new UnsupportedOperationException(); }
        public void clear() { throw new UnsupportedOperationException(); }
        @SuppressWarnings("unchecked")
        public void forEach(Consumer<? super E> action) { c.forEach((Consumer) action); }
        public boolean removeIf(java.util.function.Predicate<? super E> filter) { throw new UnsupportedOperationException(); }
    }
    public static <T> Collection<T> unmodifiableCollection(Collection<? extends T> c) { return new UnmodifiableCollection<>(c); }

    static class UnmodifiableSet<E> extends UnmodifiableCollection<E> implements Set<E> {
        UnmodifiableSet(Set<? extends E> s) { super(s); }
        public boolean equals(Object o) { return o == this || c.equals(o); }
        public int hashCode() { return c.hashCode(); }
    }
    public static <T> Set<T> unmodifiableSet(Set<? extends T> s) { return new UnmodifiableSet<>(s); }
    public static <T> SortedSet<T> unmodifiableSortedSet(SortedSet<T> s) { return s; }
    public static <T> NavigableSet<T> unmodifiableNavigableSet(NavigableSet<T> s) { return s; }

    static class UnmodifiableList<E> extends UnmodifiableCollection<E> implements List<E>, RandomAccess {
        final List<? extends E> list;
        UnmodifiableList(List<? extends E> list) { super(list); this.list = list; }
        public boolean equals(Object o) { return o == this || list.equals(o); }
        public int hashCode() { return list.hashCode(); }
        public E get(int index) { return list.get(index); }
        public E set(int index, E element) { throw new UnsupportedOperationException(); }
        public void add(int index, E element) { throw new UnsupportedOperationException(); }
        public E remove(int index) { throw new UnsupportedOperationException(); }
        public int indexOf(Object o) { return list.indexOf(o); }
        public int lastIndexOf(Object o) { return list.lastIndexOf(o); }
        public boolean addAll(int index, Collection<? extends E> c) { throw new UnsupportedOperationException(); }
        public void replaceAll(java.util.function.UnaryOperator<E> operator) { throw new UnsupportedOperationException(); }
        public void sort(Comparator<? super E> c) { throw new UnsupportedOperationException(); }
        public ListIterator<E> listIterator() { return listIterator(0); }
        public ListIterator<E> listIterator(final int index) {
            return new ListIterator<E>() {
                private final ListIterator<? extends E> i = list.listIterator(index);
                public boolean hasNext() { return i.hasNext(); }
                public E next() { return i.next(); }
                public boolean hasPrevious() { return i.hasPrevious(); }
                public E previous() { return i.previous(); }
                public int nextIndex() { return i.nextIndex(); }
                public int previousIndex() { return i.previousIndex(); }
                public void remove() { throw new UnsupportedOperationException(); }
                public void set(E e) { throw new UnsupportedOperationException(); }
                public void add(E e) { throw new UnsupportedOperationException(); }
            };
        }
        public List<E> subList(int fromIndex, int toIndex) { return new UnmodifiableList<>(list.subList(fromIndex, toIndex)); }
    }
    public static <T> List<T> unmodifiableList(List<? extends T> list) { return new UnmodifiableList<>(list); }

    static class UnmodifiableMap<K, V> implements Map<K, V>, java.io.Serializable {
        private final Map<? extends K, ? extends V> m;
        UnmodifiableMap(Map<? extends K, ? extends V> m) { this.m = Objects.requireNonNull(m); }
        public int size() { return m.size(); }
        public boolean isEmpty() { return m.isEmpty(); }
        public boolean containsKey(Object key) { return m.containsKey(key); }
        public boolean containsValue(Object val) { return m.containsValue(val); }
        public V get(Object key) { return m.get(key); }
        public V put(K key, V value) { throw new UnsupportedOperationException(); }
        public V remove(Object key) { throw new UnsupportedOperationException(); }
        public void putAll(Map<? extends K, ? extends V> m) { throw new UnsupportedOperationException(); }
        public void clear() { throw new UnsupportedOperationException(); }
        public Set<K> keySet() { return unmodifiableSet(m.keySet()); }
        @SuppressWarnings({"unchecked", "rawtypes"})
        public Set<Map.Entry<K, V>> entrySet() { return (Set) unmodifiableSet(m.entrySet()); }
        public Collection<V> values() { return unmodifiableCollection(m.values()); }
        public boolean equals(Object o) { return o == this || m.equals(o); }
        public int hashCode() { return m.hashCode(); }
        public String toString() { return m.toString(); }
        @SuppressWarnings("unchecked")
        public V getOrDefault(Object k, V defaultValue) { return ((Map<K, V>) m).getOrDefault(k, defaultValue); }
    }
    public static <K, V> Map<K, V> unmodifiableMap(Map<? extends K, ? extends V> m) { return new UnmodifiableMap<>(m); }
    @SuppressWarnings("unchecked")
    public static <K, V> SortedMap<K, V> unmodifiableSortedMap(SortedMap<K, ? extends V> m) { return (SortedMap<K, V>) m; }

    /* green threads: collections are effectively synchronized at the method level by callers */
    public static <T> Collection<T> synchronizedCollection(Collection<T> c) { return c; }
    public static <T> List<T> synchronizedList(List<T> list) { return list; }
    public static <T> Set<T> synchronizedSet(Set<T> s) { return s; }
    public static <K, V> Map<K, V> synchronizedMap(Map<K, V> m) { return m; }
    public static <E> Collection<E> checkedCollection(Collection<E> c, Class<E> type) { return c; }
    public static <E> List<E> checkedList(List<E> list, Class<E> type) { return list; }
    public static <E> Set<E> newSetFromMap(Map<E, Boolean> map) {
        return new AbstractSet<E>() {
            public int size() { return map.size(); }
            public boolean contains(Object o) { return map.containsKey(o); }
            public boolean add(E e) { return map.put(e, Boolean.TRUE) == null; }
            public boolean remove(Object o) { return map.remove(o) != null; }
            public Iterator<E> iterator() { return map.keySet().iterator(); }
        };
    }
    public static <T> Queue<T> asLifoQueue(Deque<T> deque) { return deque; }
}
