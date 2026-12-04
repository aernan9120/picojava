package java.math;

import java.util.Arrays;
import java.util.Random;

/**
 * Arbitrary precision integers. Magnitude is stored little-endian in base 10^9,
 * which keeps decimal conversion cheap; bit operations convert as needed.
 */
public class BigInteger extends Number implements Comparable<BigInteger> {
    private static final int BASE = 1000000000;
    final int signum;      /* -1, 0, 1 */
    final int[] mag;       /* little-endian base 1e9, no trailing zeros */

    public static final BigInteger ZERO = new BigInteger(0, new int[0]);
    public static final BigInteger ONE = valueOf(1);
    public static final BigInteger TWO = valueOf(2);
    public static final BigInteger TEN = valueOf(10);
    public static final BigInteger NEGATIVE_ONE = valueOf(-1);

    BigInteger(int signum, int[] mag) {
        int n = mag.length;
        while (n > 0 && mag[n - 1] == 0) n--;
        this.mag = n == mag.length ? mag : Arrays.copyOf(mag, n);
        this.signum = n == 0 ? 0 : signum;
    }
    public BigInteger(String val) { this(val, 10); }
    public BigInteger(String val, int radix) {
        if (val.isEmpty()) throw new NumberFormatException("Zero length BigInteger");
        int sign = 1, i = 0;
        if (val.charAt(0) == '-') { sign = -1; i = 1; }
        else if (val.charAt(0) == '+') i = 1;
        if (i >= val.length()) throw new NumberFormatException("Zero length BigInteger");
        BigInteger r;
        if (radix == 10) {
            for (int k = i; k < val.length(); k++) if (!Character.isDigit(val.charAt(k))) throw new NumberFormatException("For input string: \"" + val + "\"");
            String digits = val.substring(i);
            int n = (digits.length() + 8) / 9;
            int[] m = new int[n];
            int end = digits.length();
            for (int k = 0; k < n; k++) {
                int start = Math.max(0, end - 9);
                m[k] = Integer.parseInt(digits.substring(start, end));
                end = start;
            }
            r = new BigInteger(1, m);
        } else {
            r = ZERO;
            BigInteger rad = valueOf(radix);
            for (int k = i; k < val.length(); k++) {
                int d = Character.digit(val.charAt(k), radix);
                if (d < 0) throw new NumberFormatException("For input string: \"" + val + "\"");
                r = r.multiply(rad).add(valueOf(d));
            }
        }
        this.signum = r.signum == 0 ? 0 : sign;
        this.mag = r.mag;
    }
    public BigInteger(int numBits, Random rnd) {
        BigInteger r = ZERO;
        for (int i = 0; i < numBits; i++) r = r.shiftLeft(1).add(rnd.nextBoolean() ? ONE : ZERO);
        this.signum = r.signum;
        this.mag = r.mag;
    }
    public BigInteger(byte[] val) {
        BigInteger r = ZERO;
        boolean neg = val.length > 0 && val[0] < 0;
        for (byte b : val) r = r.multiply(valueOf(256)).add(valueOf(neg ? (~b & 0xff) : (b & 0xff)));
        if (neg) r = r.add(ONE).negate();
        this.signum = r.signum;
        this.mag = r.mag;
    }
    public static BigInteger valueOf(long val) {
        if (val == 0) return ZERO == null ? new BigInteger(0, new int[0]) : ZERO;
        int sign = val < 0 ? -1 : 1;
        int[] m = new int[3];
        int n = 0;
        if (val == Long.MIN_VALUE) return new BigInteger("-9223372036854775808");
        long v = Math.abs(val);
        while (v > 0) { m[n++] = (int) (v % BASE); v /= BASE; }
        return new BigInteger(sign, m);
    }

    private static int cmpMag(int[] a, int[] b) {
        if (a.length != b.length) return a.length < b.length ? -1 : 1;
        for (int i = a.length - 1; i >= 0; i--) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
        return 0;
    }
    private static int[] addMag(int[] a, int[] b) {
        int n = Math.max(a.length, b.length);
        int[] r = new int[n + 1];
        int carry = 0;
        for (int i = 0; i < n; i++) {
            int s = (i < a.length ? a[i] : 0) + (i < b.length ? b[i] : 0) + carry;
            if (s >= BASE) { s -= BASE; carry = 1; } else carry = 0;
            r[i] = s;
        }
        r[n] = carry;
        return r;
    }
    private static int[] subMag(int[] a, int[] b) { /* |a| >= |b| */
        int[] r = new int[a.length];
        int borrow = 0;
        for (int i = 0; i < a.length; i++) {
            int s = a[i] - (i < b.length ? b[i] : 0) - borrow;
            if (s < 0) { s += BASE; borrow = 1; } else borrow = 0;
            r[i] = s;
        }
        return r;
    }
    private static int[] mulMag(int[] a, int[] b) {
        long[] t = new long[a.length + b.length + 1];
        for (int i = 0; i < a.length; i++) {
            long ai = a[i];
            if (ai == 0) continue;
            long carry = 0;
            for (int j = 0; j < b.length; j++) {
                long cur = t[i + j] + ai * b[j] + carry;
                t[i + j] = cur % BASE;
                carry = cur / BASE;
            }
            int k = i + b.length;
            while (carry != 0) {
                long cur = t[k] + carry;
                t[k] = cur % BASE;
                carry = cur / BASE;
                k++;
            }
        }
        int[] r = new int[t.length];
        for (int i = 0; i < t.length; i++) r[i] = (int) t[i];
        return r;
    }
    private static int[] mulSmall(int[] a, int m) {
        int[] r = new int[a.length + 1];
        long carry = 0;
        for (int i = 0; i < a.length; i++) {
            long cur = (long) a[i] * m + carry;
            r[i] = (int) (cur % BASE);
            carry = cur / BASE;
        }
        r[a.length] = (int) carry;
        return r;
    }
    /* returns {quotient, remainder} magnitudes */
    private static int[][] divMag(int[] a, int[] b) {
        if (b.length == 1) {
            int[] q = new int[a.length];
            long rem = 0;
            for (int i = a.length - 1; i >= 0; i--) {
                long cur = a[i] + rem * BASE;
                q[i] = (int) (cur / b[0]);
                rem = cur % b[0];
            }
            return new int[][] {q, new int[] {(int) rem}};
        }
        int[] q = new int[a.length];
        BigInteger rem = ZERO;
        BigInteger divisor = new BigInteger(1, b);
        for (int i = a.length - 1; i >= 0; i--) {
            /* rem = rem * BASE + a[i] */
            int[] shifted = new int[rem.mag.length + 1];
            System.arraycopy(rem.mag, 0, shifted, 1, rem.mag.length);
            shifted[0] = a[i];
            rem = new BigInteger(1, shifted);
            /* binary search largest d with divisor*d <= rem */
            int lo = 0, hi = BASE - 1;
            if (cmpMag(rem.mag, b) < 0) { q[i] = 0; continue; }
            /* estimate from leading digits */
            long top = rem.mag[rem.mag.length - 1];
            if (rem.mag.length > b.length) top = top * BASE + rem.mag[rem.mag.length - 2];
            long btop = b[b.length - 1];
            long est = top / btop;
            lo = (int) Math.max(0, Math.min(BASE - 1, top / (btop + 1)));
            hi = (int) Math.min(BASE - 1, est + 1);
            while (lo < hi) {
                int mid = (int) (((long) lo + hi + 1) >>> 1);
                if (cmpMag(trim(mulSmall(b, mid)), rem.mag) <= 0) lo = mid; else hi = mid - 1;
            }
            q[i] = lo;
            if (lo > 0) rem = new BigInteger(1, subMag(rem.mag, trim(mulSmall(b, lo))));
        }
        return new int[][] {q, rem.mag};
    }
    private static int[] trim(int[] m) {
        int n = m.length;
        while (n > 0 && m[n - 1] == 0) n--;
        return n == m.length ? m : Arrays.copyOf(m, n);
    }

    public BigInteger add(BigInteger val) {
        if (val.signum == 0) return this;
        if (signum == 0) return val;
        if (signum == val.signum) return new BigInteger(signum, addMag(mag, val.mag));
        int c = cmpMag(mag, val.mag);
        if (c == 0) return ZERO;
        return c > 0 ? new BigInteger(signum, subMag(mag, val.mag)) : new BigInteger(val.signum, subMag(val.mag, mag));
    }
    public BigInteger subtract(BigInteger val) { return add(val.negate()); }
    public BigInteger multiply(BigInteger val) {
        if (signum == 0 || val.signum == 0) return ZERO;
        return new BigInteger(signum * val.signum, mulMag(mag, val.mag));
    }
    public BigInteger divide(BigInteger val) {
        if (val.signum == 0) throw new ArithmeticException("BigInteger divide by zero");
        if (cmpMag(mag, val.mag) < 0) return ZERO;
        return new BigInteger(signum * val.signum, divMag(mag, val.mag)[0]);
    }
    public BigInteger remainder(BigInteger val) {
        if (val.signum == 0) throw new ArithmeticException("BigInteger divide by zero");
        if (cmpMag(mag, val.mag) < 0) return this;
        return new BigInteger(signum, divMag(mag, val.mag)[1]);
    }
    public BigInteger[] divideAndRemainder(BigInteger val) {
        if (val.signum == 0) throw new ArithmeticException("BigInteger divide by zero");
        if (cmpMag(mag, val.mag) < 0) return new BigInteger[] {ZERO, this};
        int[][] qr = divMag(mag, val.mag);
        return new BigInteger[] {new BigInteger(signum * val.signum, qr[0]), new BigInteger(signum, qr[1])};
    }
    public BigInteger mod(BigInteger m) {
        if (m.signum <= 0) throw new ArithmeticException("BigInteger: modulus not positive");
        BigInteger r = remainder(m);
        return r.signum < 0 ? r.add(m) : r;
    }
    public BigInteger pow(int exponent) {
        if (exponent < 0) throw new ArithmeticException("Negative exponent");
        BigInteger result = ONE, base = this;
        while (exponent > 0) {
            if ((exponent & 1) != 0) result = result.multiply(base);
            exponent >>= 1;
            if (exponent > 0) base = base.multiply(base);
        }
        return result;
    }
    public BigInteger modPow(BigInteger exponent, BigInteger m) {
        if (m.signum <= 0) throw new ArithmeticException("BigInteger: modulus not positive");
        if (exponent.signum < 0) return modInverse(m).modPow(exponent.negate(), m);
        BigInteger result = ONE.mod(m), base = this.mod(m), e = exponent;
        while (e.signum > 0) {
            if (e.testBit(0)) result = result.multiply(base).mod(m);
            e = e.shiftRight(1);
            if (e.signum > 0) base = base.multiply(base).mod(m);
        }
        return result;
    }
    public BigInteger modInverse(BigInteger m) {
        BigInteger a = this.mod(m), b = m, x0 = ONE, x1 = ZERO;
        while (b.signum != 0) {
            BigInteger[] qr = a.divideAndRemainder(b);
            BigInteger t = x0.subtract(qr[0].multiply(x1));
            x0 = x1; x1 = t;
            a = b; b = qr[1];
        }
        if (!a.equals(ONE)) throw new ArithmeticException("BigInteger not invertible.");
        return x0.mod(m);
    }
    public BigInteger gcd(BigInteger val) {
        BigInteger a = abs(), b = val.abs();
        while (b.signum != 0) {
            BigInteger t = a.remainder(b);
            a = b;
            b = t;
        }
        return a;
    }
    public BigInteger abs() { return signum >= 0 ? this : negate(); }
    public BigInteger negate() { return new BigInteger(-signum, mag); }
    public int signum() { return signum; }
    public BigInteger shiftLeft(int n) {
        if (n < 0) return shiftRight(-n);
        return multiply(TWO.pow(n));
    }
    public BigInteger shiftRight(int n) {
        if (n < 0) return shiftLeft(-n);
        BigInteger d = TWO.pow(n);
        if (signum >= 0) return divide(d);
        BigInteger[] qr = divideAndRemainder(d);
        return qr[1].signum != 0 ? qr[0].subtract(ONE) : qr[0];
    }
    public boolean testBit(int n) {
        if (n < 0) throw new ArithmeticException("Negative bit address");
        BigInteger v = signum >= 0 ? this : this.negate().subtract(ONE);
        boolean bit = v.shiftRight(n).remainder(TWO).signum != 0;
        return signum >= 0 ? bit : !bit;
    }
    public BigInteger setBit(int n) { return testBit(n) ? this : add(TWO.pow(n)); }
    public BigInteger clearBit(int n) { return testBit(n) ? subtract(TWO.pow(n)) : this; }
    public BigInteger flipBit(int n) { return testBit(n) ? clearBit(n) : setBit(n); }
    public int bitLength() {
        BigInteger v = signum >= 0 ? this : this.negate().subtract(ONE);
        int n = 0;
        while (v.signum > 0) {
            if (v.mag.length > 2) { v = v.shiftRight(30); n += 30; }
            else { v = v.shiftRight(1); n++; }
        }
        return n;
    }
    public int bitCount() {
        int c = 0;
        BigInteger v = abs();
        while (v.signum > 0) { if (v.testBit(0)) c++; v = v.shiftRight(1); }
        return c;
    }
    public int getLowestSetBit() {
        if (signum == 0) return -1;
        int i = 0;
        while (!testBit(i)) i++;
        return i;
    }
    public BigInteger and(BigInteger val) { return bitwise(val, 0); }
    public BigInteger or(BigInteger val) { return bitwise(val, 1); }
    public BigInteger xor(BigInteger val) { return bitwise(val, 2); }
    public BigInteger andNot(BigInteger val) { return and(val.not()); }
    public BigInteger not() { return negate().subtract(ONE); }
    private BigInteger bitwise(BigInteger val, int op) {
        if (bitLength() < 63 && val.bitLength() < 63) {
            long a = longValue(), b = val.longValue();
            return valueOf(op == 0 ? a & b : op == 1 ? a | b : a ^ b);
        }
        int n = Math.max(bitLength(), val.bitLength()) + 1;
        BigInteger r = ZERO;
        for (int i = n; i >= 0; i--) {
            boolean x = testBit(i), y = val.testBit(i);
            boolean bit = op == 0 ? x && y : op == 1 ? x || y : x ^ y;
            r = r.shiftLeft(1).add(bit ? ONE : ZERO);
        }
        boolean neg = op == 0 ? signum < 0 && val.signum < 0 : op == 1 ? signum < 0 || val.signum < 0 : (signum < 0) ^ (val.signum < 0);
        if (neg) r = r.subtract(TWO.pow(n + 1));
        return r;
    }
    public boolean isProbablePrime(int certainty) {
        BigInteger n = abs();
        if (n.compareTo(TWO) < 0) return false;
        int[] small = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37};
        for (int p : small) {
            BigInteger bp = valueOf(p);
            if (n.equals(bp)) return true;
            if (n.remainder(bp).signum == 0) return false;
        }
        BigInteger d = n.subtract(ONE);
        int s = 0;
        while (!d.testBit(0)) { d = d.shiftRight(1); s++; }
        BigInteger nm1 = n.subtract(ONE);
        for (int p : small) {
            BigInteger x = valueOf(p).modPow(d, n);
            if (x.equals(ONE) || x.equals(nm1)) continue;
            boolean composite = true;
            for (int r = 1; r < s; r++) {
                x = x.multiply(x).mod(n);
                if (x.equals(nm1)) { composite = false; break; }
            }
            if (composite) return false;
        }
        return true;
    }
    public BigInteger nextProbablePrime() {
        BigInteger c = this.add(ONE);
        while (!c.isProbablePrime(50)) c = c.add(ONE);
        return c;
    }
    public static BigInteger probablePrime(int bitLength, Random rnd) {
        return new BigInteger(bitLength, rnd).setBit(bitLength - 1).nextProbablePrime();
    }
    public BigInteger sqrt() {
        if (signum < 0) throw new ArithmeticException("Negative BigInteger");
        if (signum == 0) return ZERO;
        BigInteger x = ONE.shiftLeft((bitLength() + 1) / 2);
        for (;;) {
            BigInteger y = x.add(divide(x)).shiftRight(1);
            if (y.compareTo(x) >= 0) return x;
            x = y;
        }
    }
    public int compareTo(BigInteger val) {
        if (signum != val.signum) return signum < val.signum ? -1 : 1;
        int c = cmpMag(mag, val.mag);
        return signum >= 0 ? c : -c;
    }
    public boolean equals(Object x) { return x instanceof BigInteger && compareTo((BigInteger) x) == 0; }
    public BigInteger min(BigInteger val) { return compareTo(val) < 0 ? this : val; }
    public BigInteger max(BigInteger val) { return compareTo(val) > 0 ? this : val; }
    public int hashCode() {
        int h = 0;
        for (int m : mag) h = 31 * h + m;
        return h * signum;
    }
    public String toString(int radix) {
        if (radix == 10) return toString();
        if (signum == 0) return "0";
        StringBuilder sb = new StringBuilder();
        BigInteger v = abs(), r = valueOf(radix);
        while (v.signum > 0) {
            BigInteger[] qr = v.divideAndRemainder(r);
            sb.append(Character.forDigit(qr[1].intValue(), radix));
            v = qr[0];
        }
        if (signum < 0) sb.append('-');
        return sb.reverse().toString();
    }
    public String toString() {
        if (signum == 0) return "0";
        StringBuilder sb = new StringBuilder();
        if (signum < 0) sb.append('-');
        sb.append(mag[mag.length - 1]);
        for (int i = mag.length - 2; i >= 0; i--) {
            String s = Integer.toString(mag[i]);
            for (int k = s.length(); k < 9; k++) sb.append('0');
            sb.append(s);
        }
        return sb.toString();
    }
    public byte[] toByteArray() {
        int bytes = bitLength() / 8 + 1;
        byte[] r = new byte[bytes];
        BigInteger v = this;
        if (signum < 0) v = v.add(ONE.shiftLeft(bytes * 8));
        for (int i = bytes - 1; i >= 0; i--) {
            BigInteger[] qr = v.divideAndRemainder(valueOf(256));
            r[i] = (byte) qr[1].intValue();
            v = qr[0];
        }
        return r;
    }
    public long longValue() {
        long r = 0;
        for (int i = mag.length - 1; i >= 0; i--) r = r * BASE + mag[i];
        return signum < 0 ? -r : r;
    }
    public int intValue() { return (int) longValue(); }
    public float floatValue() { return (float) doubleValue(); }
    public double doubleValue() {
        double r = 0;
        for (int i = mag.length - 1; i >= 0; i--) r = r * BASE + mag[i];
        return signum < 0 ? -r : r;
    }
    public long longValueExact() {
        if (bitLength() > 63) throw new ArithmeticException("BigInteger out of long range");
        return longValue();
    }
    public int intValueExact() {
        if (bitLength() > 31) throw new ArithmeticException("BigInteger out of int range");
        return intValue();
    }
}
