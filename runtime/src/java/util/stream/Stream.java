package java.util.stream;

import java.util.*;
import java.util.function.*;

public interface Stream<T> extends BaseStream<T, Stream<T>> {
    Stream<T> filter(Predicate<? super T> predicate);
    <R> Stream<R> map(Function<? super T, ? extends R> mapper);
    IntStream mapToInt(ToIntFunction<? super T> mapper);
    LongStream mapToLong(ToLongFunction<? super T> mapper);
    DoubleStream mapToDouble(ToDoubleFunction<? super T> mapper);
    <R> Stream<R> flatMap(Function<? super T, ? extends Stream<? extends R>> mapper);
    default IntStream flatMapToInt(Function<? super T, ? extends IntStream> mapper) {
        return IntStream.box(flatMap(t -> mapper.apply(t).boxed()));
    }
    default <R> Stream<R> mapMulti(BiConsumer<? super T, ? super Consumer<R>> mapper) {
        return flatMap(t -> {
            List<R> buf = new ArrayList<>();
            mapper.accept(t, (Consumer<R>) buf::add);
            return buf.stream();
        });
    }
    Stream<T> distinct();
    Stream<T> sorted();
    Stream<T> sorted(Comparator<? super T> comparator);
    Stream<T> peek(Consumer<? super T> action);
    Stream<T> limit(long maxSize);
    Stream<T> skip(long n);
    Stream<T> takeWhile(Predicate<? super T> predicate);
    Stream<T> dropWhile(Predicate<? super T> predicate);
    void forEach(Consumer<? super T> action);
    void forEachOrdered(Consumer<? super T> action);
    Object[] toArray();
    <A> A[] toArray(IntFunction<A[]> generator);
    T reduce(T identity, BinaryOperator<T> accumulator);
    Optional<T> reduce(BinaryOperator<T> accumulator);
    <U> U reduce(U identity, BiFunction<U, ? super T, U> accumulator, BinaryOperator<U> combiner);
    <R> R collect(Supplier<R> supplier, BiConsumer<R, ? super T> accumulator, BiConsumer<R, R> combiner);
    <R, A> R collect(Collector<? super T, A, R> collector);
    List<T> toList();
    Optional<T> min(Comparator<? super T> comparator);
    Optional<T> max(Comparator<? super T> comparator);
    long count();
    boolean anyMatch(Predicate<? super T> predicate);
    boolean allMatch(Predicate<? super T> predicate);
    boolean noneMatch(Predicate<? super T> predicate);
    Optional<T> findFirst();
    Optional<T> findAny();

    static <T> Stream<T> fromIterable(Iterable<T> it) { return new Pipeline<>(it.iterator()); }
    static <T> Stream<T> fromIterator(Iterator<T> it) { return new Pipeline<>(it); }
    static <T> Stream<T> empty() { return new Pipeline<>(Collections.<T>emptyIterator()); }
    static <T> Stream<T> of(T t) { return new Pipeline<>(Collections.singletonList(t).iterator()); }
    static <T> Stream<T> ofNullable(T t) { return t == null ? empty() : of(t); }
    @SafeVarargs
    static <T> Stream<T> of(T... values) { return new Pipeline<>(Arrays.asList(values).iterator()); }
    static <T> Stream<T> iterate(final T seed, final UnaryOperator<T> f) {
        return new Pipeline<>(new Iterator<T>() {
            T t = null;
            boolean started;
            public boolean hasNext() { return true; }
            public T next() {
                t = started ? f.apply(t) : seed;
                started = true;
                return t;
            }
        });
    }
    static <T> Stream<T> iterate(T seed, Predicate<? super T> hasNext, UnaryOperator<T> next) {
        return new Pipeline<>(new Iterator<T>() {
            T t = seed;
            boolean first = true, finished;
            public boolean hasNext() {
                if (finished) return false;
                if (!first) {
                    t = next.apply(t);
                    first = true;
                }
                if (!hasNext.test(t)) { finished = true; return false; }
                return true;
            }
            public T next() {
                if (!hasNext()) throw new NoSuchElementException();
                first = false;
                return t;
            }
        });
    }
    static <T> Stream<T> generate(Supplier<? extends T> s) {
        return new Pipeline<>(new Iterator<T>() {
            public boolean hasNext() { return true; }
            public T next() { return s.get(); }
        });
    }
    static <T> Stream<T> concat(Stream<? extends T> a, Stream<? extends T> b) {
        final Iterator<? extends T> ia = a.iterator(), ib = b.iterator();
        return new Pipeline<>(new Iterator<T>() {
            public boolean hasNext() { return ia.hasNext() || ib.hasNext(); }
            public T next() { return ia.hasNext() ? ia.next() : ib.next(); }
        });
    }
    static <T> Builder<T> builder() {
        return new Builder<T>() {
            final List<T> l = new ArrayList<>();
            public void accept(T t) { l.add(t); }
            public Stream<T> build() { return l.stream(); }
        };
    }
    interface Builder<T> extends Consumer<T> {
        void accept(T t);
        default Builder<T> add(T t) { accept(t); return this; }
        Stream<T> build();
    }
}
