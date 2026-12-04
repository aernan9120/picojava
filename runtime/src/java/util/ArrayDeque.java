package java.util;

public class ArrayDeque<E> extends AbstractCollection<E> implements Deque<E>, Cloneable, java.io.Serializable {
    Object[] elements;
    int head, tail;  /* tail = index of next free slot */
    int count;

    public ArrayDeque() { elements = new Object[16]; }
    public ArrayDeque(int numElements) { elements = new Object[Math.max(numElements, 1) + 1]; }
    public ArrayDeque(Collection<? extends E> c) { this(c.size()); addAll(c); }

    private void grow() {
        Object[] a = new Object[elements.length * 2];
        for (int i = 0; i < count; i++) a[i] = elements[(head + i) % elements.length];
        elements = a;
        head = 0;
        tail = count;
    }
    public void addFirst(E e) {
        if (e == null) throw new NullPointerException();
        if (count == elements.length) grow();
        head = (head - 1 + elements.length) % elements.length;
        elements[head] = e;
        count++;
    }
    public void addLast(E e) {
        if (e == null) throw new NullPointerException();
        if (count == elements.length) grow();
        elements[tail] = e;
        tail = (tail + 1) % elements.length;
        count++;
    }
    public boolean offerFirst(E e) { addFirst(e); return true; }
    public boolean offerLast(E e) { addLast(e); return true; }
    public E removeFirst() { E e = pollFirst(); if (e == null) throw new NoSuchElementException(); return e; }
    public E removeLast() { E e = pollLast(); if (e == null) throw new NoSuchElementException(); return e; }
    @SuppressWarnings("unchecked")
    public E pollFirst() {
        if (count == 0) return null;
        E e = (E) elements[head];
        elements[head] = null;
        head = (head + 1) % elements.length;
        count--;
        return e;
    }
    @SuppressWarnings("unchecked")
    public E pollLast() {
        if (count == 0) return null;
        tail = (tail - 1 + elements.length) % elements.length;
        E e = (E) elements[tail];
        elements[tail] = null;
        count--;
        return e;
    }
    public E getFirst() { E e = peekFirst(); if (e == null) throw new NoSuchElementException(); return e; }
    public E getLast() { E e = peekLast(); if (e == null) throw new NoSuchElementException(); return e; }
    @SuppressWarnings("unchecked")
    public E peekFirst() { return count == 0 ? null : (E) elements[head]; }
    @SuppressWarnings("unchecked")
    public E peekLast() { return count == 0 ? null : (E) elements[(tail - 1 + elements.length) % elements.length]; }
    @SuppressWarnings("unchecked")
    private E at(int i) { return (E) elements[(head + i) % elements.length]; }
    private void removeAt(int i) {
        for (int k = i; k < count - 1; k++) elements[(head + k) % elements.length] = elements[(head + k + 1) % elements.length];
        tail = (tail - 1 + elements.length) % elements.length;
        elements[tail] = null;
        count--;
    }
    public boolean removeFirstOccurrence(Object o) {
        for (int i = 0; i < count; i++) if (Objects.equals(o, at(i))) { removeAt(i); return true; }
        return false;
    }
    public boolean removeLastOccurrence(Object o) {
        for (int i = count - 1; i >= 0; i--) if (Objects.equals(o, at(i))) { removeAt(i); return true; }
        return false;
    }
    public boolean add(E e) { addLast(e); return true; }
    public boolean offer(E e) { return offerLast(e); }
    public E remove() { return removeFirst(); }
    public E poll() { return pollFirst(); }
    public E element() { return getFirst(); }
    public E peek() { return peekFirst(); }
    public void push(E e) { addFirst(e); }
    public E pop() { return removeFirst(); }
    public int size() { return count; }
    public boolean isEmpty() { return count == 0; }
    public Iterator<E> iterator() {
        return new Iterator<E>() {
            int i = 0, last = -1;
            public boolean hasNext() { return i < count; }
            public E next() {
                if (i >= count) throw new NoSuchElementException();
                last = i;
                return at(i++);
            }
            public void remove() {
                if (last < 0) throw new IllegalStateException();
                removeAt(last);
                i = last;
                last = -1;
            }
        };
    }
    public Iterator<E> descendingIterator() {
        return new Iterator<E>() {
            int i = count - 1, last = -1;
            public boolean hasNext() { return i >= 0; }
            public E next() {
                if (i < 0) throw new NoSuchElementException();
                last = i;
                return at(i--);
            }
            public void remove() {
                if (last < 0) throw new IllegalStateException();
                removeAt(last);
                last = -1;
            }
        };
    }
    public boolean contains(Object o) {
        for (int i = 0; i < count; i++) if (Objects.equals(o, at(i))) return true;
        return false;
    }
    public boolean remove(Object o) { return removeFirstOccurrence(o); }
    public void clear() {
        for (int i = 0; i < elements.length; i++) elements[i] = null;
        head = tail = count = 0;
    }
    public Object[] toArray() {
        Object[] a = new Object[count];
        for (int i = 0; i < count; i++) a[i] = at(i);
        return a;
    }
    public ArrayDeque<E> clone() { return new ArrayDeque<>(this); }
}
