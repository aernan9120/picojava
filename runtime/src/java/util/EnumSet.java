package java.util;

/** Bit-mask EnumSet supporting up to 64 constants. */
public class EnumSet<E extends Enum<E>> extends AbstractSet<E> implements Cloneable, java.io.Serializable {
    private final Class<E> type;
    private final E[] universe;
    private long bits;

    private EnumSet(Class<E> type) {
        this.type = type;
        this.universe = type.getEnumConstants();
        if (universe.length > 64) throw new UnsupportedOperationException("EnumSet supports at most 64 constants");
    }
    public static <E extends Enum<E>> EnumSet<E> noneOf(Class<E> elementType) { return new EnumSet<>(elementType); }
    public static <E extends Enum<E>> EnumSet<E> allOf(Class<E> elementType) {
        EnumSet<E> s = new EnumSet<>(elementType);
        s.bits = s.universe.length == 64 ? -1L : (1L << s.universe.length) - 1;
        return s;
    }
    public static <E extends Enum<E>> EnumSet<E> copyOf(EnumSet<E> s) { return s.clone(); }
    public static <E extends Enum<E>> EnumSet<E> copyOf(Collection<E> c) {
        if (c instanceof EnumSet) return ((EnumSet<E>) c).clone();
        Iterator<E> i = c.iterator();
        E first = i.next();
        EnumSet<E> result = noneOf(first.getDeclaringClass());
        result.addAll(c);
        return result;
    }
    public static <E extends Enum<E>> EnumSet<E> complementOf(EnumSet<E> s) {
        EnumSet<E> r = allOf(s.type);
        r.bits &= ~s.bits;
        return r;
    }
    @SafeVarargs
    public static <E extends Enum<E>> EnumSet<E> of(E first, E... rest) {
        EnumSet<E> s = noneOf(first.getDeclaringClass());
        s.add(first);
        for (E e : rest) s.add(e);
        return s;
    }
    public static <E extends Enum<E>> EnumSet<E> of(E e) { EnumSet<E> s = noneOf(e.getDeclaringClass()); s.add(e); return s; }
    public static <E extends Enum<E>> EnumSet<E> range(E from, E to) {
        EnumSet<E> s = noneOf(from.getDeclaringClass());
        for (int i = from.ordinal(); i <= to.ordinal(); i++) s.bits |= 1L << i;
        return s;
    }
    public Iterator<E> iterator() {
        return new Iterator<E>() {
            long unseen = bits, last = 0;
            public boolean hasNext() { return unseen != 0; }
            public E next() {
                if (unseen == 0) throw new NoSuchElementException();
                last = unseen & -unseen;
                unseen -= last;
                return universe[Long.numberOfTrailingZeros(last)];
            }
            public void remove() {
                if (last == 0) throw new IllegalStateException();
                bits &= ~last;
                last = 0;
            }
        };
    }
    public int size() { return Long.bitCount(bits); }
    public boolean isEmpty() { return bits == 0; }
    public boolean contains(Object e) {
        if (e == null || ((Enum<?>) e).getDeclaringClass() != type) return false;
        return (bits & (1L << ((Enum<?>) e).ordinal())) != 0;
    }
    public boolean add(E e) {
        if (e == null) throw new NullPointerException();
        long old = bits;
        bits |= (1L << e.ordinal());
        return bits != old;
    }
    public boolean remove(Object e) {
        if (!contains(e)) return false;
        bits &= ~(1L << ((Enum<?>) e).ordinal());
        return true;
    }
    public void clear() { bits = 0; }
    public EnumSet<E> clone() {
        EnumSet<E> s = new EnumSet<>(type);
        s.bits = bits;
        return s;
    }
}
