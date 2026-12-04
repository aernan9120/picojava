package java.util.stream;

import java.util.*;
import java.util.function.*;

public final class Collectors {
    private Collectors() {}

    static final class Impl<T, A, R> implements Collector<T, A, R> {
        private final Supplier<A> supplier;
        private final BiConsumer<A, T> accumulator;
        private final BinaryOperator<A> combiner;
        private final Function<A, R> finisher;
        private final Set<Characteristics> ch;
        Impl(Supplier<A> supplier, BiConsumer<A, T> accumulator, BinaryOperator<A> combiner, Function<A, R> finisher, boolean identity) {
            this.supplier = supplier;
            this.accumulator = accumulator;
            this.combiner = combiner;
            this.finisher = finisher;
            this.ch = identity ? Collections.singleton(Characteristics.IDENTITY_FINISH) : Collections.<Characteristics>emptySet();
        }
        public Supplier<A> supplier() { return supplier; }
        public BiConsumer<A, T> accumulator() { return accumulator; }
        public BinaryOperator<A> combiner() { return combiner; }
        public Function<A, R> finisher() { return finisher; }
        public Set<Characteristics> characteristics() { return ch; }
    }

    private static <A> BinaryOperator<A> noCombine() { return (a, b) -> { throw new UnsupportedOperationException(); }; }

    public static <T, C extends Collection<T>> Collector<T, ?, C> toCollection(Supplier<C> collectionFactory) {
        return new Impl<>(collectionFactory, Collection<T>::add, noCombine(), x -> x, true);
    }
    public static <T> Collector<T, ?, List<T>> toList() {
        return new Impl<T, List<T>, List<T>>(ArrayList::new, List::add, noCombine(), x -> x, true);
    }
    public static <T> Collector<T, ?, List<T>> toUnmodifiableList() {
        return new Impl<T, List<T>, List<T>>(ArrayList::new, List::add, noCombine(), Collections::unmodifiableList, false);
    }
    public static <T> Collector<T, ?, Set<T>> toSet() {
        return new Impl<T, Set<T>, Set<T>>(HashSet::new, Set::add, noCombine(), x -> x, true);
    }
    public static <T> Collector<T, ?, Set<T>> toUnmodifiableSet() {
        return new Impl<T, Set<T>, Set<T>>(HashSet::new, Set::add, noCombine(), Collections::unmodifiableSet, false);
    }
    public static Collector<CharSequence, ?, String> joining() { return joining("", "", ""); }
    public static Collector<CharSequence, ?, String> joining(CharSequence delimiter) { return joining(delimiter, "", ""); }
    public static Collector<CharSequence, ?, String> joining(CharSequence delimiter, CharSequence prefix, CharSequence suffix) {
        return new Impl<CharSequence, StringJoiner, String>(() -> new StringJoiner(delimiter, prefix, suffix), StringJoiner::add,
            StringJoiner::merge, StringJoiner::toString, false);
    }
    public static <T, U, A, R> Collector<T, ?, R> mapping(Function<? super T, ? extends U> mapper, Collector<? super U, A, R> downstream) {
        BiConsumer<A, ? super U> acc = downstream.accumulator();
        return new Impl<T, A, R>(downstream.supplier(), (r, t) -> ((BiConsumer<A, U>) acc).accept(r, mapper.apply(t)),
            downstream.combiner(), downstream.finisher(), false);
    }
    public static <T, A, R> Collector<T, ?, R> filtering(Predicate<? super T> predicate, Collector<? super T, A, R> downstream) {
        BiConsumer<A, ? super T> acc = downstream.accumulator();
        return new Impl<T, A, R>(downstream.supplier(), (r, t) -> { if (predicate.test(t)) ((BiConsumer<A, T>) acc).accept(r, t); },
            downstream.combiner(), downstream.finisher(), false);
    }
    public static <T, U, A, R> Collector<T, ?, R> flatMapping(Function<? super T, ? extends Stream<? extends U>> mapper, Collector<? super U, A, R> downstream) {
        BiConsumer<A, ? super U> acc = downstream.accumulator();
        return new Impl<T, A, R>(downstream.supplier(), (r, t) -> {
            Stream<? extends U> s = mapper.apply(t);
            if (s != null) s.forEach(u -> ((BiConsumer<A, U>) acc).accept(r, u));
        }, downstream.combiner(), downstream.finisher(), false);
    }
    public static <T, A, R, RR> Collector<T, A, RR> collectingAndThen(Collector<T, A, R> downstream, Function<R, RR> finisher) {
        return new Impl<>(downstream.supplier(), downstream.accumulator(), downstream.combiner(), downstream.finisher().andThen(finisher), false);
    }
    public static <T> Collector<T, ?, Long> counting() { return summingLong(e -> 1L); }
    public static <T> Collector<T, ?, Optional<T>> minBy(Comparator<? super T> comparator) { return reducing(BinaryOperator.minBy(comparator)); }
    public static <T> Collector<T, ?, Optional<T>> maxBy(Comparator<? super T> comparator) { return reducing(BinaryOperator.maxBy(comparator)); }
    public static <T> Collector<T, ?, Integer> summingInt(ToIntFunction<? super T> mapper) {
        return new Impl<T, int[], Integer>(() -> new int[1], (a, t) -> a[0] += mapper.applyAsInt(t), noCombine(), a -> a[0], false);
    }
    public static <T> Collector<T, ?, Long> summingLong(ToLongFunction<? super T> mapper) {
        return new Impl<T, long[], Long>(() -> new long[1], (a, t) -> a[0] += mapper.applyAsLong(t), noCombine(), a -> a[0], false);
    }
    public static <T> Collector<T, ?, Double> summingDouble(ToDoubleFunction<? super T> mapper) {
        return new Impl<T, double[], Double>(() -> new double[1], (a, t) -> a[0] += mapper.applyAsDouble(t), noCombine(), a -> a[0], false);
    }
    public static <T> Collector<T, ?, Double> averagingInt(ToIntFunction<? super T> mapper) {
        return new Impl<T, long[], Double>(() -> new long[2], (a, t) -> { a[0] += mapper.applyAsInt(t); a[1]++; }, noCombine(),
            a -> (a[1] == 0) ? 0.0d : (double) a[0] / a[1], false);
    }
    public static <T> Collector<T, ?, Double> averagingLong(ToLongFunction<? super T> mapper) {
        return new Impl<T, long[], Double>(() -> new long[2], (a, t) -> { a[0] += mapper.applyAsLong(t); a[1]++; }, noCombine(),
            a -> (a[1] == 0) ? 0.0d : (double) a[0] / a[1], false);
    }
    public static <T> Collector<T, ?, Double> averagingDouble(ToDoubleFunction<? super T> mapper) {
        return new Impl<T, double[], Double>(() -> new double[2], (a, t) -> { a[0] += mapper.applyAsDouble(t); a[1]++; }, noCombine(),
            a -> (a[1] == 0) ? 0.0d : a[0] / a[1], false);
    }
    public static <T> Collector<T, ?, IntSummaryStatistics> summarizingInt(ToIntFunction<? super T> mapper) {
        return new Impl<T, IntSummaryStatistics, IntSummaryStatistics>(IntSummaryStatistics::new, (r, t) -> r.accept(mapper.applyAsInt(t)), noCombine(), x -> x, true);
    }
    public static <T> Collector<T, ?, DoubleSummaryStatistics> summarizingDouble(ToDoubleFunction<? super T> mapper) {
        return new Impl<T, DoubleSummaryStatistics, DoubleSummaryStatistics>(DoubleSummaryStatistics::new, (r, t) -> r.accept(mapper.applyAsDouble(t)), noCombine(), x -> x, true);
    }
    public static <T> Collector<T, ?, T> reducing(T identity, BinaryOperator<T> op) {
        return new Impl<T, Object[], T>(() -> new Object[] {identity}, (a, t) -> a[0] = op.apply(cast(a[0]), t), noCombine(), a -> cast(a[0]), false);
    }
    @SuppressWarnings("unchecked")
    private static <T> T cast(Object o) { return (T) o; }
    public static <T> Collector<T, ?, Optional<T>> reducing(BinaryOperator<T> op) {
        return new Impl<T, Object[], Optional<T>>(() -> new Object[] {null, Boolean.FALSE}, (a, t) -> {
            if (a[1] == Boolean.TRUE) a[0] = op.apply(cast(a[0]), t);
            else { a[0] = t; a[1] = Boolean.TRUE; }
        }, noCombine(), a -> a[1] == Boolean.TRUE ? Optional.of(cast(a[0])) : Optional.empty(), false);
    }
    public static <T, U> Collector<T, ?, U> reducing(U identity, Function<? super T, ? extends U> mapper, BinaryOperator<U> op) {
        return new Impl<T, Object[], U>(() -> new Object[] {identity}, (a, t) -> a[0] = op.apply(cast(a[0]), mapper.apply(t)), noCombine(), a -> cast(a[0]), false);
    }
    public static <T, K> Collector<T, ?, Map<K, List<T>>> groupingBy(Function<? super T, ? extends K> classifier) {
        return groupingBy(classifier, HashMap::new, toList());
    }
    public static <T, K, A, D> Collector<T, ?, Map<K, D>> groupingBy(Function<? super T, ? extends K> classifier, Collector<? super T, A, D> downstream) {
        return groupingBy(classifier, HashMap::new, downstream);
    }
    @SuppressWarnings("unchecked")
    public static <T, K, D, A, M extends Map<K, D>> Collector<T, ?, M> groupingBy(Function<? super T, ? extends K> classifier,
                                                                                Supplier<M> mapFactory, Collector<? super T, A, D> downstream) {
        Supplier<A> ds = downstream.supplier();
        BiConsumer<A, ? super T> da = downstream.accumulator();
        Function<A, D> df = downstream.finisher();
        return new Impl<T, Map<K, A>, M>(() -> (Map<K, A>) mapFactory.get(), (m, t) -> {
            K key = Objects.requireNonNull(classifier.apply(t), "element cannot be mapped to a null key");
            A container = m.computeIfAbsent(key, k -> ds.get());
            ((BiConsumer<A, T>) da).accept(container, t);
        }, noCombine(), m -> {
            M result = mapFactory.get();
            for (Map.Entry<K, A> e : m.entrySet()) ((Map<K, Object>) result).put(e.getKey(), df.apply(e.getValue()));
            return result;
        }, false);
    }
    public static <T> Collector<T, ?, Map<Boolean, List<T>>> partitioningBy(Predicate<? super T> predicate) {
        return partitioningBy(predicate, toList());
    }
    @SuppressWarnings("unchecked")
    public static <T, D, A> Collector<T, ?, Map<Boolean, D>> partitioningBy(Predicate<? super T> predicate, Collector<? super T, A, D> downstream) {
        Supplier<A> ds = downstream.supplier();
        BiConsumer<A, ? super T> da = downstream.accumulator();
        return new Impl<T, Object[], Map<Boolean, D>>(() -> new Object[] {ds.get(), ds.get()},
            (a, t) -> ((BiConsumer<A, T>) da).accept((A) a[predicate.test(t) ? 1 : 0], t), noCombine(), a -> {
                Map<Boolean, D> m = new LinkedHashMap<>();
                m.put(false, downstream.finisher().apply((A) a[0]));
                m.put(true, downstream.finisher().apply((A) a[1]));
                return m;
            }, false);
    }
    public static <T, K, U> Collector<T, ?, Map<K, U>> toMap(Function<? super T, ? extends K> keyMapper, Function<? super T, ? extends U> valueMapper) {
        return new Impl<T, Map<K, U>, Map<K, U>>(HashMap::new, (m, t) -> {
            K k = keyMapper.apply(t);
            U v = Objects.requireNonNull(valueMapper.apply(t));
            U u = m.putIfAbsent(k, v);
            if (u != null) throw new IllegalStateException("Duplicate key " + k + " (attempted merging values " + u + " and " + v + ")");
        }, noCombine(), x -> x, true);
    }
    public static <T, K, U> Collector<T, ?, Map<K, U>> toUnmodifiableMap(Function<? super T, ? extends K> keyMapper, Function<? super T, ? extends U> valueMapper) {
        return collectingAndThen(toMap(keyMapper, valueMapper), Collections::unmodifiableMap);
    }
    public static <T, K, U> Collector<T, ?, Map<K, U>> toMap(Function<? super T, ? extends K> keyMapper, Function<? super T, ? extends U> valueMapper,
                                                              BinaryOperator<U> mergeFunction) {
        return toMap(keyMapper, valueMapper, mergeFunction, HashMap::new);
    }
    public static <T, K, U, M extends Map<K, U>> Collector<T, ?, M> toMap(Function<? super T, ? extends K> keyMapper,
                                                                           Function<? super T, ? extends U> valueMapper,
                                                                           BinaryOperator<U> mergeFunction, Supplier<M> mapFactory) {
        return new Impl<T, M, M>(mapFactory, (m, t) -> m.merge(keyMapper.apply(t), valueMapper.apply(t), mergeFunction), noCombine(), x -> x, true);
    }
    public static <T, R1, R2, R> Collector<T, ?, R> teeing(Collector<? super T, ?, R1> downstream1, Collector<? super T, ?, R2> downstream2,
                                                          BiFunction<? super R1, ? super R2, R> merger) {
        return collectingAndThen(toList(), l -> merger.apply(l.stream().collect(downstream1), l.stream().collect(downstream2)));
    }
}
