package java.util.stream;

import java.util.*;
import java.util.function.*;

public final class LongStream implements BaseStream<Long, LongStream> {
    final Stream<Long> s;
    private LongStream(Stream<Long> s) { this.s = s; }
    static LongStream box(Stream<Long> s) { return new LongStream(s); }
    public static LongStream of(long... values) {
        Long[] a = new Long[values.length];
        for (int i = 0; i < a.length; i++) a[i] = values[i];
        return new LongStream(Stream.of(a));
    }
    public static LongStream empty() { return new LongStream(Stream.empty()); }
    public static LongStream range(long startInclusive, long endExclusive) {
        return new LongStream(Stream.fromIterator(new Iterator<Long>() {
            long i = startInclusive;
            public boolean hasNext() { return i < endExclusive; }
            public Long next() { if (i >= endExclusive) throw new NoSuchElementException(); return i++; }
        }));
    }
    public static LongStream rangeClosed(long a, long b) { return range(a, b + 1); }
    public static LongStream iterate(long seed, LongUnaryOperator f) { return new LongStream(Stream.iterate(seed, x -> f.applyAsLong(x))); }
    public static LongStream generate(LongSupplier sp) { return new LongStream(Stream.generate(sp::getAsLong)); }
    public LongStream filter(LongPredicate p) { return new LongStream(s.filter(p::test)); }
    public LongStream map(LongUnaryOperator m) { return new LongStream(s.map(m::applyAsLong)); }
    public <U> Stream<U> mapToObj(LongFunction<? extends U> m) { return s.map(m::apply); }
    public IntStream mapToInt(LongToIntFunction m) { return IntStream.box(s.map(m::applyAsInt)); }
    public DoubleStream mapToDouble(LongToDoubleFunction m) { return DoubleStream.box(s.map(m::applyAsDouble)); }
    public LongStream distinct() { return new LongStream(s.distinct()); }
    public LongStream sorted() { return new LongStream(s.sorted()); }
    public LongStream limit(long n) { return new LongStream(s.limit(n)); }
    public LongStream skip(long n) { return new LongStream(s.skip(n)); }
    public LongStream peek(LongConsumer a) { return new LongStream(s.peek(a::accept)); }
    public void forEach(LongConsumer action) { s.forEach(action::accept); }
    public long[] toArray() {
        Object[] a = s.toArray();
        long[] r = new long[a.length];
        for (int i = 0; i < a.length; i++) r[i] = (Long) a[i];
        return r;
    }
    public long reduce(long identity, LongBinaryOperator op) { return s.reduce(identity, op::applyAsLong); }
    public OptionalLong reduce(LongBinaryOperator op) {
        Optional<Long> o = s.reduce(op::applyAsLong);
        return o.isPresent() ? OptionalLong.of(o.get()) : OptionalLong.empty();
    }
    public long sum() { long t = 0; Iterator<Long> it = s.iterator(); while (it.hasNext()) t += it.next(); return t; }
    public OptionalLong min() { return reduce(Math::min); }
    public OptionalLong max() { return reduce(Math::max); }
    public long count() { return s.count(); }
    public OptionalDouble average() {
        long n = 0;
        double t = 0;
        Iterator<Long> it = s.iterator();
        while (it.hasNext()) { t += it.next(); n++; }
        return n == 0 ? OptionalDouble.empty() : OptionalDouble.of(t / n);
    }
    public LongSummaryStatistics summaryStatistics() {
        LongSummaryStatistics st = new LongSummaryStatistics();
        forEach(st);
        return st;
    }
    public boolean anyMatch(LongPredicate p) { return s.anyMatch(p::test); }
    public boolean allMatch(LongPredicate p) { return s.allMatch(p::test); }
    public boolean noneMatch(LongPredicate p) { return s.noneMatch(p::test); }
    public OptionalLong findFirst() { Optional<Long> o = s.findFirst(); return o.isPresent() ? OptionalLong.of(o.get()) : OptionalLong.empty(); }
    public Stream<Long> boxed() { return s; }
    public Iterator<Long> iterator() { return s.iterator(); }
    public boolean isParallel() { return false; }
    public LongStream sequential() { return this; }
    public LongStream parallel() { return this; }
    public LongStream unordered() { return this; }
    public LongStream onClose(Runnable r) { s.onClose(r); return this; }
    public void close() { s.close(); }
}
