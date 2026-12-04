package java.util;

public final class UUID implements java.io.Serializable, Comparable<UUID> {
    private final long mostSigBits, leastSigBits;
    private static Random rng;
    public UUID(long mostSigBits, long leastSigBits) { this.mostSigBits = mostSigBits; this.leastSigBits = leastSigBits; }
    public static synchronized UUID randomUUID() {
        if (rng == null) rng = new Random();
        long msb = rng.nextLong(), lsb = rng.nextLong();
        msb = (msb & ~0xF000L) | 0x4000L;
        lsb = (lsb & 0x3FFFFFFFFFFFFFFFL) | 0x8000000000000000L;
        return new UUID(msb, lsb);
    }
    public static UUID fromString(String name) {
        String[] c = name.split("-");
        if (c.length != 5) throw new IllegalArgumentException("Invalid UUID string: " + name);
        long msb = (Long.parseLong(c[0], 16) << 32) | (Long.parseLong(c[1], 16) << 16) | Long.parseLong(c[2], 16);
        long lsb = (Long.parseLong(c[3], 16) << 48) | Long.parseUnsignedLong(c[4], 16);
        return new UUID(msb, lsb);
    }
    public long getMostSignificantBits() { return mostSigBits; }
    public long getLeastSignificantBits() { return leastSigBits; }
    private static String digits(long val, int digits) {
        long hi = 1L << (digits * 4);
        return Long.toHexString(hi | (val & (hi - 1))).substring(1);
    }
    public String toString() {
        return digits(mostSigBits >> 32, 8) + "-" + digits(mostSigBits >> 16, 4) + "-" + digits(mostSigBits, 4) + "-"
            + digits(leastSigBits >> 48, 4) + "-" + digits(leastSigBits, 12);
    }
    public int hashCode() { long h = mostSigBits ^ leastSigBits; return ((int) (h >> 32)) ^ (int) h; }
    public boolean equals(Object obj) {
        return obj instanceof UUID && ((UUID) obj).mostSigBits == mostSigBits && ((UUID) obj).leastSigBits == leastSigBits;
    }
    public int compareTo(UUID val) {
        int c = Long.compare(mostSigBits, val.mostSigBits);
        return c != 0 ? c : Long.compare(leastSigBits, val.leastSigBits);
    }
}
