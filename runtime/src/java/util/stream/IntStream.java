package java.util.stream;

import java.util.*;
import java.util.function.*;

/** IntStream implemented on top of a boxed Stream<Integer>. */
public final class IntStream implements BaseStream<Integer, IntStream> {
    final Stream<Integer> s;
    private IntStream(Stream<Integer> s) { this.s = s; }
    static IntStream box(Stream<Integer> s) { return new IntStream(s); }

    public static IntStream of(int... values) {
        Integer[] a = new Integer[values.length];
        for (int i = 0; i < a.length; i++) a[i] = values[i];
        return new IntStream(Stream.of(a));
    }
    public static IntStream of(int t) { return new IntStream(Stream.of(t)); }
    public static IntStream empty() { return new IntStream(Stream.empty()); }
    public static IntStream range(int startInclusive, int endExclusive) {
        return new IntStream(Stream.fromIterator(new Iterator<Integer>() {
            int i = startInclusive;
            public boolean hasNext() { return i < endExclusive; }
            public Integer next() { if (i >= endExclusive) throw new NoSuchElementException(); return i++; }
        }));
    }
    public static IntStream rangeClosed(int startInclusive, int endInclusive) {
        if (endInclusive == Integer.MAX_VALUE) throw new UnsupportedOperationException("rangeClosed to MAX_VALUE");
        return range(startInclusive, endInclusive + 1);
    }
    public static IntStream iterate(int seed, IntUnaryOperator f) { return new IntStream(Stream.iterate(seed, x -> f.applyAsInt(x))); }
    public static IntStream iterate(int seed, IntPredicate hasNext, IntUnaryOperator next) {
        return new IntStream(Stream.iterate(seed, x -> hasNext.test(x), x -> next.applyAsInt(x)));
    }
    public static IntStream generate(IntSupplier s) { return new IntStream(Stream.generate(s::getAsInt)); }
    public static IntStream concat(IntStream a, IntStream b) { return new IntStream(Stream.concat(a.s, b.s)); }

    public IntStream filter(IntPredicate predicate) { return new IntStream(s.filter(predicate::test)); }
    public IntStream map(IntUnaryOperator mapper) { return new IntStream(s.map(mapper::applyAsInt)); }
    public <U> Stream<U> mapToObj(IntFunction<? extends U> mapper) { return s.map(mapper::apply); }
    public LongStream mapToLong(IntToLongFunction mapper) { return LongStream.box(s.map(mapper::applyAsLong)); }
    public DoubleStream mapToDouble(IntToDoubleFunction mapper) { return DoubleStream.box(s.map(mapper::applyAsDouble)); }
    public LongStream asLongStream() { return LongStream.box(s.map(i -> (long) i)); }
    public DoubleStream asDoubleStream() { return DoubleStream.box(s.map(i -> (double) i)); }
    public IntStream flatMap(IntFunction<? extends IntStream> mapper) { return new IntStream(s.flatMap(i -> mapper.apply(i).s)); }
    public IntStream distinct() { return new IntStream(s.distinct()); }
    public IntStream sorted() { return new IntStream(s.sorted()); }
    public IntStream peek(IntConsumer action) { return new IntStream(s.peek(action::accept)); }
    public IntStream limit(long maxSize) { return new IntStream(s.limit(maxSize)); }
    public IntStream skip(long n) { return new IntStream(s.skip(n)); }
    public IntStream takeWhile(IntPredicate p) { return new IntStream(s.takeWhile(p::test)); }
    public IntStream dropWhile(IntPredicate p) { return new IntStream(s.dropWhile(p::test)); }
    public void forEach(IntConsumer action) { s.forEach(action::accept); }
    public void forEachOrdered(IntConsumer action) { s.forEach(action::accept); }
    public int[] toArray() {
        Object[] a = s.toArray();
        int[] r = new int[a.length];
        for (int i = 0; i < a.length; i++) r[i] = (Integer) a[i];
        return r;
    }
    public int reduce(int identity, IntBinaryOperator op) { return s.reduce(identity, op::applyAsInt); }
    public OptionalInt reduce(IntBinaryOperator op) {
        Optional<Integer> o = s.reduce(op::applyAsInt);
        return o.isPresent() ? OptionalInt.of(o.get()) : OptionalInt.empty();
    }
    public <R> R collect(Supplier<R> supplier, ObjIntConsumer<R> accumulator, BiConsumer<R, R> combiner) {
        return s.collect(supplier, accumulator::accept, combiner);
    }
    public int sum() { int t = 0; Iterator<Integer> it = s.iterator(); while (it.hasNext()) t += it.next(); return t; }
    public OptionalInt min() { return reduce(Math::min); }
    public OptionalInt max() { return reduce(Math::max); }
    public long count() { return s.count(); }
    public OptionalDouble average() {
        long n = 0, t = 0;
        Iterator<Integer> it = s.iterator();
        while (it.hasNext()) { t += it.next(); n++; }
        return n == 0 ? OptionalDouble.empty() : OptionalDouble.of((double) t / n);
    }
    public IntSummaryStatistics summaryStatistics() {
        IntSummaryStatistics st = new IntSummaryStatistics();
        forEach(st);
        return st;
    }
    public boolean anyMatch(IntPredicate p) { return s.anyMatch(p::test); }
    public boolean allMatch(IntPredicate p) { return s.allMatch(p::test); }
    public boolean noneMatch(IntPredicate p) { return s.noneMatch(p::test); }
    public OptionalInt findFirst() { Optional<Integer> o = s.findFirst(); return o.isPresent() ? OptionalInt.of(o.get()) : OptionalInt.empty(); }
    public OptionalInt findAny() { return findFirst(); }
    public Stream<Integer> boxed() { return s; }
    public Iterator<Integer> iterator() { return s.iterator(); }
    public boolean isParallel() { return false; }
    public IntStream sequential() { return this; }
    public IntStream parallel() { return this; }
    public IntStream unordered() { return this; }
    public IntStream onClose(Runnable r) { s.onClose(r); return this; }
    public void close() { s.close(); }
}
