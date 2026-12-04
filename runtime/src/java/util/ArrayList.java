package java.util;

import java.util.function.Consumer;
import java.util.function.Predicate;
import java.util.function.UnaryOperator;

public class ArrayList<E> extends AbstractList<E> implements List<E>, RandomAccess, Cloneable, java.io.Serializable {
    private static final Object[] EMPTY = {};
    Object[] elementData;
    private int size;

    public ArrayList(int initialCapacity) {
        if (initialCapacity < 0) throw new IllegalArgumentException("Illegal Capacity: " + initialCapacity);
        elementData = initialCapacity == 0 ? EMPTY : new Object[initialCapacity];
    }
    public ArrayList() { elementData = EMPTY; }
    public ArrayList(Collection<? extends E> c) {
        Object[] a = c.toArray();
        size = a.length;
        elementData = a.getClass() == Object[].class ? a : Arrays.copyOf(a, size, Object[].class);
    }
    public void trimToSize() {
        modCount++;
        if (size < elementData.length) elementData = Arrays.copyOf(elementData, size);
    }
    public void ensureCapacity(int minCapacity) {
        if (minCapacity > elementData.length) grow(minCapacity);
    }
    private void grow(int minCapacity) {
        int n = elementData.length + (elementData.length >> 1);
        if (n < 10) n = 10;
        if (n < minCapacity) n = minCapacity;
        elementData = Arrays.copyOf(elementData, n);
    }
    public int size() { return size; }
    public boolean isEmpty() { return size == 0; }
    public boolean contains(Object o) { return indexOf(o) >= 0; }
    public int indexOf(Object o) {
        Object[] es = elementData;
        if (o == null) {
            for (int i = 0; i < size; i++) if (es[i] == null) return i;
        } else {
            for (int i = 0; i < size; i++) if (o.equals(es[i])) return i;
        }
        return -1;
    }
    public int lastIndexOf(Object o) {
        Object[] es = elementData;
        for (int i = size - 1; i >= 0; i--) if (Objects.equals(o, es[i])) return i;
        return -1;
    }
    @SuppressWarnings("unchecked")
    public Object clone() {
        try {
            ArrayList<E> v = (ArrayList<E>) super.clone();
            v.elementData = Arrays.copyOf(elementData, size);
            v.modCount = 0;
            return v;
        } catch (CloneNotSupportedException e) {
            throw new InternalError(e);
        }
    }
    public Object[] toArray() { return Arrays.copyOf(elementData, size); }
    @SuppressWarnings("unchecked")
    public <T> T[] toArray(T[] a) {
        if (a.length < size) return (T[]) Arrays.copyOf(elementData, size, a.getClass());
        System.arraycopy(elementData, 0, a, 0, size);
        if (a.length > size) a[size] = null;
        return a;
    }
    @SuppressWarnings("unchecked")
    E elementData(int index) { return (E) elementData[index]; }
    private void rangeCheck(int index) {
        if (index >= size || index < 0) throw new IndexOutOfBoundsException("Index " + index + " out of bounds for length " + size);
    }
    public E get(int index) {
        rangeCheck(index);
        return elementData(index);
    }
    public E set(int index, E element) {
        rangeCheck(index);
        E oldValue = elementData(index);
        elementData[index] = element;
        return oldValue;
    }
    public boolean add(E e) {
        modCount++;
        if (size == elementData.length) grow(size + 1);
        elementData[size++] = e;
        return true;
    }
    public void add(int index, E element) {
        if (index > size || index < 0) throw new IndexOutOfBoundsException("Index: " + index + ", Size: " + size);
        modCount++;
        if (size == elementData.length) grow(size + 1);
        System.arraycopy(elementData, index, elementData, index + 1, size - index);
        elementData[index] = element;
        size++;
    }
    public E remove(int index) {
        rangeCheck(index);
        modCount++;
        E oldValue = elementData(index);
        int numMoved = size - index - 1;
        if (numMoved > 0) System.arraycopy(elementData, index + 1, elementData, index, numMoved);
        elementData[--size] = null;
        return oldValue;
    }
    public boolean remove(Object o) {
        int i = indexOf(o);
        if (i < 0) return false;
        remove(i);
        return true;
    }
    public void clear() {
        modCount++;
        for (int i = 0; i < size; i++) elementData[i] = null;
        size = 0;
    }
    public boolean addAll(Collection<? extends E> c) {
        Object[] a = c.toArray();
        modCount++;
        int numNew = a.length;
        if (numNew == 0) return false;
        if (size + numNew > elementData.length) grow(size + numNew);
        System.arraycopy(a, 0, elementData, size, numNew);
        size += numNew;
        return true;
    }
    public boolean addAll(int index, Collection<? extends E> c) {
        if (index > size || index < 0) throw new IndexOutOfBoundsException("Index: " + index + ", Size: " + size);
        Object[] a = c.toArray();
        modCount++;
        int numNew = a.length;
        if (numNew == 0) return false;
        if (size + numNew > elementData.length) grow(size + numNew);
        int numMoved = size - index;
        if (numMoved > 0) System.arraycopy(elementData, index, elementData, index + numNew, numMoved);
        System.arraycopy(a, 0, elementData, index, numNew);
        size += numNew;
        return true;
    }
    protected void removeRange(int fromIndex, int toIndex) {
        modCount++;
        System.arraycopy(elementData, toIndex, elementData, fromIndex, size - toIndex);
        int newSize = size - (toIndex - fromIndex);
        for (int i = newSize; i < size; i++) elementData[i] = null;
        size = newSize;
    }
    public boolean removeIf(Predicate<? super E> filter) {
        int j = 0;
        boolean removed = false;
        for (int i = 0; i < size; i++) {
            E e = elementData(i);
            if (filter.test(e)) removed = true;
            else elementData[j++] = e;
        }
        for (int i = j; i < size; i++) elementData[i] = null;
        if (removed) modCount++;
        size = j;
        return removed;
    }
    public void forEach(Consumer<? super E> action) {
        int expected = modCount;
        for (int i = 0; i < size && modCount == expected; i++) action.accept(elementData(i));
        if (modCount != expected) throw new ConcurrentModificationException();
    }
    public void replaceAll(UnaryOperator<E> operator) {
        for (int i = 0; i < size; i++) elementData[i] = operator.apply(elementData(i));
        modCount++;
    }
    @SuppressWarnings("unchecked")
    public void sort(Comparator<? super E> c) {
        Arrays.sort((E[]) elementData, 0, size, c);
        modCount++;
    }
    public Iterator<E> iterator() {
        return new Iterator<E>() {
            int cursor, lastRet = -1, expected = modCount;
            public boolean hasNext() { return cursor != size; }
            public E next() {
                if (modCount != expected) throw new ConcurrentModificationException();
                if (cursor >= size) throw new NoSuchElementException();
                lastRet = cursor;
                return elementData(cursor++);
            }
            public void remove() {
                if (lastRet < 0) throw new IllegalStateException();
                if (modCount != expected) throw new ConcurrentModificationException();
                ArrayList.this.remove(lastRet);
                cursor = lastRet;
                lastRet = -1;
                expected = modCount;
            }
        };
    }
}
