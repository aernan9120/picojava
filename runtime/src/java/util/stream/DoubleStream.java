package java.util.stream;

import java.util.*;
import java.util.function.*;

public final class DoubleStream implements BaseStream<Double, DoubleStream> {
    final Stream<Double> s;
    private DoubleStream(Stream<Double> s) { this.s = s; }
    static DoubleStream box(Stream<Double> s) { return new DoubleStream(s); }
    public static DoubleStream of(double... values) {
        Double[] a = new Double[values.length];
        for (int i = 0; i < a.length; i++) a[i] = values[i];
        return new DoubleStream(Stream.of(a));
    }
    public static DoubleStream empty() { return new DoubleStream(Stream.empty()); }
    public static DoubleStream iterate(double seed, DoubleUnaryOperator f) { return new DoubleStream(Stream.iterate(seed, x -> f.applyAsDouble(x))); }
    public static DoubleStream generate(DoubleSupplier sp) { return new DoubleStream(Stream.generate(sp::getAsDouble)); }
    public DoubleStream filter(DoublePredicate p) { return new DoubleStream(s.filter(p::test)); }
    public DoubleStream map(DoubleUnaryOperator m) { return new DoubleStream(s.map(m::applyAsDouble)); }
    public <U> Stream<U> mapToObj(DoubleFunction<? extends U> m) { return s.map(m::apply); }
    public IntStream mapToInt(DoubleToIntFunction m) { return IntStream.box(s.map(m::applyAsInt)); }
    public LongStream mapToLong(DoubleToLongFunction m) { return LongStream.box(s.map(m::applyAsLong)); }
    public DoubleStream distinct() { return new DoubleStream(s.distinct()); }
    public DoubleStream sorted() { return new DoubleStream(s.sorted()); }
    public DoubleStream limit(long n) { return new DoubleStream(s.limit(n)); }
    public DoubleStream skip(long n) { return new DoubleStream(s.skip(n)); }
    public DoubleStream peek(DoubleConsumer a) { return new DoubleStream(s.peek(a::accept)); }
    public void forEach(DoubleConsumer action) { s.forEach(action::accept); }
    public double[] toArray() {
        Object[] a = s.toArray();
        double[] r = new double[a.length];
        for (int i = 0; i < a.length; i++) r[i] = (Double) a[i];
        return r;
    }
    public double reduce(double identity, DoubleBinaryOperator op) { return s.reduce(identity, op::applyAsDouble); }
    public OptionalDouble reduce(DoubleBinaryOperator op) {
        Optional<Double> o = s.reduce(op::applyAsDouble);
        return o.isPresent() ? OptionalDouble.of(o.get()) : OptionalDouble.empty();
    }
    public double sum() { double t = 0; Iterator<Double> it = s.iterator(); while (it.hasNext()) t += it.next(); return t; }
    public OptionalDouble min() { return reduce(Math::min); }
    public OptionalDouble max() { return reduce(Math::max); }
    public long count() { return s.count(); }
    public OptionalDouble average() {
        long n = 0;
        double t = 0;
        Iterator<Double> it = s.iterator();
        while (it.hasNext()) { t += it.next(); n++; }
        return n == 0 ? OptionalDouble.empty() : OptionalDouble.of(t / n);
    }
    public DoubleSummaryStatistics summaryStatistics() {
        DoubleSummaryStatistics st = new DoubleSummaryStatistics();
        forEach(st);
        return st;
    }
    public boolean anyMatch(DoublePredicate p) { return s.anyMatch(p::test); }
    public boolean allMatch(DoublePredicate p) { return s.allMatch(p::test); }
    public boolean noneMatch(DoublePredicate p) { return s.noneMatch(p::test); }
    public OptionalDouble findFirst() { Optional<Double> o = s.findFirst(); return o.isPresent() ? OptionalDouble.of(o.get()) : OptionalDouble.empty(); }
    public Stream<Double> boxed() { return s; }
    public Iterator<Double> iterator() { return s.iterator(); }
    public boolean isParallel() { return false; }
    public DoubleStream sequential() { return this; }
    public DoubleStream parallel() { return this; }
    public DoubleStream unordered() { return this; }
    public DoubleStream onClose(Runnable r) { s.onClose(r); return this; }
    public void close() { s.close(); }
}
