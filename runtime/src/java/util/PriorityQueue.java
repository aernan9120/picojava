package java.util;

public class PriorityQueue<E> extends AbstractQueue<E> implements java.io.Serializable {
    private Object[] queue;
    private int size;
    private final Comparator<? super E> comparator;
    private int modCount;

    public PriorityQueue() { this(11, null); }
    public PriorityQueue(int initialCapacity) { this(initialCapacity, null); }
    public PriorityQueue(Comparator<? super E> comparator) { this(11, comparator); }
    public PriorityQueue(int initialCapacity, Comparator<? super E> comparator) {
        if (initialCapacity < 1) throw new IllegalArgumentException();
        this.queue = new Object[initialCapacity];
        this.comparator = comparator;
    }
    public PriorityQueue(Collection<? extends E> c) {
        this(Math.max(1, c.size()), null);
        addAll(c);
    }
    @SuppressWarnings("unchecked")
    private int cmp(Object a, Object b) {
        return comparator != null ? comparator.compare((E) a, (E) b) : ((Comparable<? super E>) a).compareTo((E) b);
    }
    public boolean add(E e) { return offer(e); }
    public boolean offer(E e) {
        if (e == null) throw new NullPointerException();
        modCount++;
        if (size >= queue.length) queue = Arrays.copyOf(queue, queue.length * 2 + 2);
        int k = size++;
        while (k > 0) {
            int parent = (k - 1) >>> 1;
            Object p = queue[parent];
            if (cmp(e, p) >= 0) break;
            queue[k] = p;
            k = parent;
        }
        queue[k] = e;
        return true;
    }
    @SuppressWarnings("unchecked")
    public E peek() { return size == 0 ? null : (E) queue[0]; }
    private int indexOf(Object o) {
        if (o != null) for (int i = 0; i < size; i++) if (o.equals(queue[i])) return i;
        return -1;
    }
    public boolean remove(Object o) {
        int i = indexOf(o);
        if (i == -1) return false;
        removeAt(i);
        return true;
    }
    public boolean contains(Object o) { return indexOf(o) >= 0; }
    public Object[] toArray() { return Arrays.copyOf(queue, size); }
    public Iterator<E> iterator() {
        return new Iterator<E>() {
            int cursor = 0, lastRet = -1, expected = modCount;
            public boolean hasNext() { return cursor < size; }
            @SuppressWarnings("unchecked")
            public E next() {
                if (expected != modCount) throw new ConcurrentModificationException();
                if (cursor >= size) throw new NoSuchElementException();
                lastRet = cursor;
                return (E) queue[cursor++];
            }
            public void remove() {
                if (lastRet < 0) throw new IllegalStateException();
                removeAt(lastRet);
                cursor = lastRet;
                lastRet = -1;
                expected = modCount;
            }
        };
    }
    public int size() { return size; }
    public void clear() {
        modCount++;
        for (int i = 0; i < size; i++) queue[i] = null;
        size = 0;
    }
    @SuppressWarnings("unchecked")
    public E poll() {
        if (size == 0) return null;
        int s = --size;
        modCount++;
        E result = (E) queue[0];
        Object x = queue[s];
        queue[s] = null;
        if (s != 0) siftDown(0, x);
        return result;
    }
    private void removeAt(int i) {
        modCount++;
        int s = --size;
        if (s == i) queue[i] = null;
        else {
            Object moved = queue[s];
            queue[s] = null;
            siftDown(i, moved);
            if (queue[i] == moved) {
                int k = i;
                while (k > 0) {
                    int parent = (k - 1) >>> 1;
                    Object p = queue[parent];
                    if (cmp(moved, p) >= 0) break;
                    queue[k] = p;
                    k = parent;
                }
                queue[k] = moved;
            }
        }
    }
    private void siftDown(int k, Object x) {
        int half = size >>> 1;
        while (k < half) {
            int child = (k << 1) + 1;
            Object c = queue[child];
            int right = child + 1;
            if (right < size && cmp(c, queue[right]) > 0) c = queue[child = right];
            if (cmp(x, c) <= 0) break;
            queue[k] = c;
            k = child;
        }
        queue[k] = x;
    }
    public Comparator<? super E> comparator() { return comparator; }
}
