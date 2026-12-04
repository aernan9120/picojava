package java.util.stream;

import java.util.*;
import java.util.function.*;

/** Lazy, sequential, iterator-based implementation of Stream. */
final class Pipeline<T> implements Stream<T> {
    private final Iterator<T> src;
    private List<Runnable> closeHandlers;
    private boolean consumed;

    Pipeline(Iterator<T> src) { this.src = src; }

    private Iterator<T> take() {
        if (consumed) throw new IllegalStateException("stream has already been operated upon or closed");
        consumed = true;
        return src;
    }
    private <R> Pipeline<R> chain(Iterator<R> it) {
        Pipeline<R> p = new Pipeline<>(it);
        p.closeHandlers = closeHandlers;
        return p;
    }

    public Iterator<T> iterator() { return take(); }
    public Spliterator<T> spliterator() { return Spliterators.spliteratorUnknownSize(take(), 0); }
    public boolean isParallel() { return false; }
    public Stream<T> sequential() { return this; }
    public Stream<T> parallel() { return this; }
    public Stream<T> unordered() { return this; }
    public Stream<T> onClose(Runnable closeHandler) {
        if (closeHandlers == null) closeHandlers = new ArrayList<>();
        closeHandlers.add(closeHandler);
        return this;
    }
    public void close() {
        if (closeHandlers != null) for (Runnable r : closeHandlers) r.run();
        closeHandlers = null;
    }

    public Stream<T> filter(Predicate<? super T> predicate) {
        final Iterator<T> it = take();
        return chain(new Iterator<T>() {
            T nextItem;
            boolean ready;
            public boolean hasNext() {
                while (!ready && it.hasNext()) {
                    T t = it.next();
                    if (predicate.test(t)) { nextItem = t; ready = true; }
                }
                return ready;
            }
            public T next() {
                if (!hasNext()) throw new NoSuchElementException();
                ready = false;
                T t = nextItem;
                nextItem = null;
                return t;
            }
        });
    }
    public <R> Stream<R> map(Function<? super T, ? extends R> mapper) {
        final Iterator<T> it = take();
        return chain(new Iterator<R>() {
            public boolean hasNext() { return it.hasNext(); }
            public R next() { return mapper.apply(it.next()); }
        });
    }
    public IntStream mapToInt(ToIntFunction<? super T> mapper) { return IntStream.box(map(t -> mapper.applyAsInt(t))); }
    public LongStream mapToLong(ToLongFunction<? super T> mapper) { return LongStream.box(map(t -> mapper.applyAsLong(t))); }
    public DoubleStream mapToDouble(ToDoubleFunction<? super T> mapper) { return DoubleStream.box(map(t -> mapper.applyAsDouble(t))); }
    public <R> Stream<R> flatMap(Function<? super T, ? extends Stream<? extends R>> mapper) {
        final Iterator<T> it = take();
        return chain(new Iterator<R>() {
            Iterator<? extends R> cur = Collections.emptyIterator();
            public boolean hasNext() {
                while (!cur.hasNext()) {
                    if (!it.hasNext()) return false;
                    Stream<? extends R> s = mapper.apply(it.next());
                    cur = s == null ? Collections.<R>emptyIterator() : s.iterator();
                }
                return true;
            }
            public R next() {
                if (!hasNext()) throw new NoSuchElementException();
                return cur.next();
            }
        });
    }
    public Stream<T> distinct() {
        final Iterator<T> it = take();
        final Set<T> seen = new HashSet<>();
        return chain(new Iterator<T>() {
            T nextItem;
            boolean ready;
            public boolean hasNext() {
                while (!ready && it.hasNext()) {
                    T t = it.next();
                    if (seen.add(t)) { nextItem = t; ready = true; }
                }
                return ready;
            }
            public T next() {
                if (!hasNext()) throw new NoSuchElementException();
                ready = false;
                return nextItem;
            }
        });
    }
    public Stream<T> sorted() { return sorted(null); }
    @SuppressWarnings("unchecked")
    public Stream<T> sorted(Comparator<? super T> comparator) {
        List<T> l = drain();
        Object[] a = l.toArray();
        Arrays.sort(a, (Comparator<Object>) comparator);
        return chain(Arrays.asList((T[]) a).iterator());
    }
    private List<T> drain() {
        Iterator<T> it = take();
        List<T> l = new ArrayList<>();
        while (it.hasNext()) l.add(it.next());
        return l;
    }
    public Stream<T> peek(Consumer<? super T> action) {
        final Iterator<T> it = take();
        return chain(new Iterator<T>() {
            public boolean hasNext() { return it.hasNext(); }
            public T next() { T t = it.next(); action.accept(t); return t; }
        });
    }
    public Stream<T> limit(long maxSize) {
        if (maxSize < 0) throw new IllegalArgumentException(Long.toString(maxSize));
        final Iterator<T> it = take();
        return chain(new Iterator<T>() {
            long n = 0;
            public boolean hasNext() { return n < maxSize && it.hasNext(); }
            public T next() {
                if (n >= maxSize) throw new NoSuchElementException();
                n++;
                return it.next();
            }
        });
    }
    public Stream<T> skip(long count) {
        final Iterator<T> it = take();
        return chain(new Iterator<T>() {
            boolean skipped;
            void doSkip() {
                if (!skipped) {
                    skipped = true;
                    for (long k = 0; k < count && it.hasNext(); k++) it.next();
                }
            }
            public boolean hasNext() { doSkip(); return it.hasNext(); }
            public T next() { doSkip(); return it.next(); }
        });
    }
    public Stream<T> takeWhile(Predicate<? super T> predicate) {
        final Iterator<T> it = take();
        return chain(new Iterator<T>() {
            T nextItem;
            boolean ready, done;
            public boolean hasNext() {
                if (done) return false;
                if (!ready) {
                    if (!it.hasNext()) { done = true; return false; }
                    nextItem = it.next();
                    if (!predicate.test(nextItem)) { done = true; return false; }
                    ready = true;
                }
                return true;
            }
            public T next() {
                if (!hasNext()) throw new NoSuchElementException();
                ready = false;
                return nextItem;
            }
        });
    }
    public Stream<T> dropWhile(Predicate<? super T> predicate) {
        final Iterator<T> it = take();
        return chain(new Iterator<T>() {
            T first;
            boolean dropped, haveFirst;
            void drop() {
                if (dropped) return;
                dropped = true;
                while (it.hasNext()) {
                    T t = it.next();
                    if (!predicate.test(t)) { first = t; haveFirst = true; return; }
                }
            }
            public boolean hasNext() { drop(); return haveFirst || it.hasNext(); }
            public T next() {
                drop();
                if (haveFirst) { haveFirst = false; return first; }
                return it.next();
            }
        });
    }
    public void forEach(Consumer<? super T> action) {
        Iterator<T> it = take();
        while (it.hasNext()) action.accept(it.next());
    }
    public void forEachOrdered(Consumer<? super T> action) { forEach(action); }
    public Object[] toArray() { return drain().toArray(); }
    public <A> A[] toArray(IntFunction<A[]> generator) {
        List<T> l = drain();
        return l.toArray(generator.apply(l.size()));
    }
    public T reduce(T identity, BinaryOperator<T> accumulator) {
        T result = identity;
        Iterator<T> it = take();
        while (it.hasNext()) result = accumulator.apply(result, it.next());
        return result;
    }
    public Optional<T> reduce(BinaryOperator<T> accumulator) {
        Iterator<T> it = take();
        if (!it.hasNext()) return Optional.empty();
        T result = it.next();
        while (it.hasNext()) result = accumulator.apply(result, it.next());
        return Optional.of(result);
    }
    public <U> U reduce(U identity, BiFunction<U, ? super T, U> accumulator, BinaryOperator<U> combiner) {
        U result = identity;
        Iterator<T> it = take();
        while (it.hasNext()) result = accumulator.apply(result, it.next());
        return result;
    }
    public <R> R collect(Supplier<R> supplier, BiConsumer<R, ? super T> accumulator, BiConsumer<R, R> combiner) {
        R r = supplier.get();
        Iterator<T> it = take();
        while (it.hasNext()) accumulator.accept(r, it.next());
        return r;
    }
    @SuppressWarnings("unchecked")
    public <R, A> R collect(Collector<? super T, A, R> collector) {
        A container = collector.supplier().get();
        BiConsumer<A, ? super T> acc = collector.accumulator();
        Iterator<T> it = take();
        while (it.hasNext()) acc.accept(container, it.next());
        if (collector.characteristics().contains(Collector.Characteristics.IDENTITY_FINISH)) return (R) container;
        return collector.finisher().apply(container);
    }
    public List<T> toList() { return Collections.unmodifiableList(drain()); }
    public Optional<T> min(Comparator<? super T> comparator) {
        return reduce((a, b) -> comparator.compare(a, b) <= 0 ? a : b);
    }
    public Optional<T> max(Comparator<? super T> comparator) {
        return reduce((a, b) -> comparator.compare(a, b) >= 0 ? a : b);
    }
    public long count() {
        Iterator<T> it = take();
        long n = 0;
        while (it.hasNext()) { it.next(); n++; }
        return n;
    }
    public boolean anyMatch(Predicate<? super T> predicate) {
        Iterator<T> it = take();
        while (it.hasNext()) if (predicate.test(it.next())) return true;
        return false;
    }
    public boolean allMatch(Predicate<? super T> predicate) {
        Iterator<T> it = take();
        while (it.hasNext()) if (!predicate.test(it.next())) return false;
        return true;
    }
    public boolean noneMatch(Predicate<? super T> predicate) { return !anyMatch(predicate); }
    public Optional<T> findFirst() {
        Iterator<T> it = take();
        return it.hasNext() ? Optional.ofNullable(it.next()) : Optional.empty();
    }
    public Optional<T> findAny() { return findFirst(); }
}
