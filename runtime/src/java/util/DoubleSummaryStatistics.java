package java.util;

import java.util.function.DoubleConsumer;

public class DoubleSummaryStatistics implements DoubleConsumer {
    private long count;
    private double sum, min = Double.POSITIVE_INFINITY, max = Double.NEGATIVE_INFINITY;
    public DoubleSummaryStatistics() {}
    public void accept(double value) { ++count; sum += value; min = Math.min(min, value); max = Math.max(max, value); }
    public final long getCount() { return count; }
    public final double getSum() { return sum; }
    public final double getMin() { return min; }
    public final double getMax() { return max; }
    public final double getAverage() { return getCount() > 0 ? getSum() / getCount() : 0.0d; }
    public String toString() { return "DoubleSummaryStatistics{count=" + count + ", sum=" + sum + ", min=" + min + ", average=" + getAverage() + ", max=" + max + "}"; }
}
