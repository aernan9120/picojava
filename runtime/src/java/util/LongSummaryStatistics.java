package java.util;

import java.util.function.IntConsumer;
import java.util.function.LongConsumer;

public class LongSummaryStatistics implements LongConsumer, IntConsumer {
    private long count, sum;
    private long min = Long.MAX_VALUE, max = Long.MIN_VALUE;
    public LongSummaryStatistics() {}
    public void accept(int value) { accept((long) value); }
    public void accept(long value) { ++count; sum += value; min = Math.min(min, value); max = Math.max(max, value); }
    public final long getCount() { return count; }
    public final long getSum() { return sum; }
    public final long getMin() { return min; }
    public final long getMax() { return max; }
    public final double getAverage() { return getCount() > 0 ? (double) getSum() / getCount() : 0.0d; }
    public String toString() { return "LongSummaryStatistics{count=" + count + ", sum=" + sum + ", min=" + min + ", average=" + getAverage() + ", max=" + max + "}"; }
}
