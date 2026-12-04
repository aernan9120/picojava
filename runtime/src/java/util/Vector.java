package java.util;

public class Vector<E> extends AbstractList<E> implements List<E>, RandomAccess, Cloneable, java.io.Serializable {
    protected Object[] elementData;
    protected int elementCount;
    protected int capacityIncrement;

    public Vector(int initialCapacity, int capacityIncrement) {
        elementData = new Object[initialCapacity];
        this.capacityIncrement = capacityIncrement;
    }
    public Vector(int initialCapacity) { this(initialCapacity, 0); }
    public Vector() { this(10); }
    public Vector(Collection<? extends E> c) {
        elementData = c.toArray();
        elementCount = elementData.length;
        if (elementData.getClass() != Object[].class) elementData = Arrays.copyOf(elementData, elementCount, Object[].class);
    }
    private void grow(int min) {
        int n = elementData.length + (capacityIncrement > 0 ? capacityIncrement : Math.max(elementData.length, 1));
        if (n < min) n = min;
        elementData = Arrays.copyOf(elementData, n);
    }
    public synchronized void ensureCapacity(int minCapacity) { if (minCapacity > elementData.length) grow(minCapacity); }
    public synchronized int size() { return elementCount; }
    public synchronized boolean isEmpty() { return elementCount == 0; }
    public synchronized int capacity() { return elementData.length; }
    public Enumeration<E> elements() {
        return new Enumeration<E>() {
            int count = 0;
            public boolean hasMoreElements() { return count < elementCount; }
            public E nextElement() {
                synchronized (Vector.this) {
                    if (count < elementCount) return elementData(count++);
                }
                throw new NoSuchElementException("Vector Enumeration");
            }
        };
    }
    public boolean contains(Object o) { return indexOf(o, 0) >= 0; }
    public int indexOf(Object o) { return indexOf(o, 0); }
    public synchronized int indexOf(Object o, int index) {
        for (int i = index; i < elementCount; i++) if (Objects.equals(o, elementData[i])) return i;
        return -1;
    }
    public synchronized int lastIndexOf(Object o) {
        for (int i = elementCount - 1; i >= 0; i--) if (Objects.equals(o, elementData[i])) return i;
        return -1;
    }
    @SuppressWarnings("unchecked")
    E elementData(int index) { return (E) elementData[index]; }
    public synchronized E elementAt(int index) {
        if (index >= elementCount) throw new ArrayIndexOutOfBoundsException(index + " >= " + elementCount);
        return elementData(index);
    }
    public synchronized E firstElement() { if (elementCount == 0) throw new NoSuchElementException(); return elementData(0); }
    public synchronized E lastElement() { if (elementCount == 0) throw new NoSuchElementException(); return elementData(elementCount - 1); }
    public synchronized void setElementAt(E obj, int index) { elementData[index] = obj; }
    public synchronized void removeElementAt(int index) { remove(index); }
    public synchronized void insertElementAt(E obj, int index) { add(index, obj); }
    public synchronized void addElement(E obj) { add(obj); }
    public synchronized boolean removeElement(Object obj) { return remove(obj); }
    public synchronized void removeAllElements() { clear(); }
    public synchronized void copyInto(Object[] anArray) { System.arraycopy(elementData, 0, anArray, 0, elementCount); }
    public synchronized E get(int index) {
        if (index >= elementCount || index < 0) throw new ArrayIndexOutOfBoundsException(index);
        return elementData(index);
    }
    public synchronized E set(int index, E element) {
        if (index >= elementCount || index < 0) throw new ArrayIndexOutOfBoundsException(index);
        E oldValue = elementData(index);
        elementData[index] = element;
        return oldValue;
    }
    public synchronized boolean add(E e) {
        modCount++;
        if (elementCount == elementData.length) grow(elementCount + 1);
        elementData[elementCount++] = e;
        return true;
    }
    public synchronized void add(int index, E element) {
        if (index > elementCount || index < 0) throw new ArrayIndexOutOfBoundsException(index);
        modCount++;
        if (elementCount == elementData.length) grow(elementCount + 1);
        System.arraycopy(elementData, index, elementData, index + 1, elementCount - index);
        elementData[index] = element;
        elementCount++;
    }
    public synchronized E remove(int index) {
        if (index >= elementCount || index < 0) throw new ArrayIndexOutOfBoundsException(index);
        modCount++;
        E oldValue = elementData(index);
        int numMoved = elementCount - index - 1;
        if (numMoved > 0) System.arraycopy(elementData, index + 1, elementData, index, numMoved);
        elementData[--elementCount] = null;
        return oldValue;
    }
    public synchronized boolean remove(Object o) {
        int i = indexOf(o);
        if (i < 0) return false;
        remove(i);
        return true;
    }
    public synchronized void clear() {
        modCount++;
        for (int i = 0; i < elementCount; i++) elementData[i] = null;
        elementCount = 0;
    }
    public synchronized Object clone() { return new Vector<>(this); }
    public synchronized void setSize(int newSize) {
        if (newSize > elementData.length) grow(newSize);
        for (int i = newSize; i < elementCount; i++) elementData[i] = null;
        elementCount = newSize;
        modCount++;
    }
    public synchronized Object[] toArray() { return Arrays.copyOf(elementData, elementCount); }
}
