package java.util.concurrent;

import java.util.*;

public class CopyOnWriteArrayList<E> extends ArrayList<E> {
    public CopyOnWriteArrayList() { super(); }
    public CopyOnWriteArrayList(Collection<? extends E> c) { super(c); }
    public synchronized boolean add(E e) { return super.add(e); }
    public synchronized boolean remove(Object o) { return super.remove(o); }
    public synchronized E remove(int index) { return super.remove(index); }
    public synchronized E set(int index, E e) { return super.set(index, e); }
    public synchronized boolean addIfAbsent(E e) { return !contains(e) && add(e); }
    public synchronized Iterator<E> iterator() { return new ArrayList<>(this).iterator(); }
}
