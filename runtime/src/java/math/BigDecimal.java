package java.math;

/** Arbitrary precision decimal: unscaledValue * 10^-scale. */
public class BigDecimal extends Number implements Comparable<BigDecimal> {
    private final BigInteger intVal;
    private final int scale;

    public static final BigDecimal ZERO = new BigDecimal(BigInteger.ZERO, 0);
    public static final BigDecimal ONE = new BigDecimal(BigInteger.ONE, 0);
    public static final BigDecimal TWO = new BigDecimal(BigInteger.TWO, 0);
    public static final BigDecimal TEN = new BigDecimal(BigInteger.TEN, 0);
    public static final int ROUND_UP = 0, ROUND_DOWN = 1, ROUND_CEILING = 2, ROUND_FLOOR = 3, ROUND_HALF_UP = 4,
        ROUND_HALF_DOWN = 5, ROUND_HALF_EVEN = 6, ROUND_UNNECESSARY = 7;

    public BigDecimal(BigInteger unscaledVal, int scale) { this.intVal = unscaledVal; this.scale = scale; }
    public BigDecimal(BigInteger val) { this(val, 0); }
    public BigDecimal(int val) { this(BigInteger.valueOf(val), 0); }
    public BigDecimal(long val) { this(BigInteger.valueOf(val), 0); }
    public BigDecimal(double val) { this(Double.toString(val)); }
    public BigDecimal(char[] in) { this(new String(in)); }
    public BigDecimal(String val) {
        String s = val.trim();
        int exp = 0;
        int e = Math.max(s.indexOf('e'), s.indexOf('E'));
        if (e >= 0) {
            exp = Integer.parseInt(s.substring(e + 1).replace("+", ""));
            s = s.substring(0, e);
        }
        int dot = s.indexOf('.');
        int sc = 0;
        if (dot >= 0) {
            sc = s.length() - dot - 1;
            s = s.substring(0, dot) + s.substring(dot + 1);
        }
        if (s.isEmpty() || s.equals("-") || s.equals("+")) throw new NumberFormatException("Character array is missing \"exponent\" mark 'e' or 'E'.");
        this.intVal = new BigInteger(s);
        this.scale = sc - exp;
    }
    public static BigDecimal valueOf(long val) { return new BigDecimal(BigInteger.valueOf(val), 0); }
    public static BigDecimal valueOf(long unscaledVal, int scale) { return new BigDecimal(BigInteger.valueOf(unscaledVal), scale); }
    public static BigDecimal valueOf(double val) { return new BigDecimal(Double.toString(val)); }

    public int scale() { return scale; }
    public BigInteger unscaledValue() { return intVal; }
    public int signum() { return intVal.signum(); }
    public int precision() {
        String s = intVal.abs().toString();
        return intVal.signum() == 0 ? 1 : s.length();
    }

    private static BigInteger tenPow(int n) { return BigInteger.TEN.pow(n); }
    private BigInteger scaledTo(int newScale) {
        return newScale >= scale ? intVal.multiply(tenPow(newScale - scale)) : intVal.divide(tenPow(scale - newScale));
    }
    public BigDecimal add(BigDecimal augend) {
        int s = Math.max(scale, augend.scale);
        return new BigDecimal(scaledTo(s).add(augend.scaledTo(s)), s);
    }
    public BigDecimal add(BigDecimal augend, MathContext mc) { return add(augend).round(mc); }
    public BigDecimal subtract(BigDecimal subtrahend) { return add(subtrahend.negate()); }
    public BigDecimal subtract(BigDecimal subtrahend, MathContext mc) { return subtract(subtrahend).round(mc); }
    public BigDecimal multiply(BigDecimal multiplicand) { return new BigDecimal(intVal.multiply(multiplicand.intVal), scale + multiplicand.scale); }
    public BigDecimal multiply(BigDecimal multiplicand, MathContext mc) { return multiply(multiplicand).round(mc); }
    public BigDecimal divide(BigDecimal divisor, int scale, RoundingMode roundingMode) {
        if (divisor.signum() == 0) throw new ArithmeticException("Division by zero");
        /* this/divisor = (a/10^s1)/(b/10^s2); want q with given scale */
        int shift = scale + divisor.scale - this.scale;
        BigInteger num = intVal, den = divisor.intVal;
        if (shift >= 0) num = num.multiply(tenPow(shift));
        else den = den.multiply(tenPow(-shift));
        return new BigDecimal(roundDiv(num, den, roundingMode), scale);
    }
    public BigDecimal divide(BigDecimal divisor, int scale, int roundingMode) { return divide(divisor, scale, RoundingMode.values()[roundingMode]); }
    public BigDecimal divide(BigDecimal divisor, RoundingMode roundingMode) { return divide(divisor, scale, roundingMode); }
    public BigDecimal divide(BigDecimal divisor, int roundingMode) { return divide(divisor, scale, RoundingMode.values()[roundingMode]); }
    public BigDecimal divide(BigDecimal divisor) {
        if (divisor.signum() == 0) throw new ArithmeticException("Division by zero");
        /* exact division: try increasing scales */
        for (int extra = 0; extra < 64; extra++) {
            int s = Math.max(scale, 0) + extra;
            BigDecimal q = divide(divisor, s, RoundingMode.DOWN);
            if (q.multiply(divisor).compareTo(this) == 0) return q.stripTrailingZerosKeepScale(Math.max(scale - divisor.scale, 0));
        }
        throw new ArithmeticException("Non-terminating decimal expansion; no exact representable decimal result.");
    }
    public BigDecimal divide(BigDecimal divisor, MathContext mc) {
        if (mc.getPrecision() == 0) return divide(divisor);
        int s = mc.getPrecision() - (precision() - scale) + (divisor.precision() - divisor.scale) + 2;
        return divide(divisor, Math.max(s, 0), mc.getRoundingMode()).round(mc);
    }
    private BigDecimal stripTrailingZerosKeepScale(int minScale) {
        BigInteger v = intVal;
        int s = scale;
        while (s > minScale && v.signum() != 0 && v.remainder(BigInteger.TEN).signum() == 0) {
            v = v.divide(BigInteger.TEN);
            s--;
        }
        return new BigDecimal(v, s);
    }
    public BigDecimal remainder(BigDecimal divisor) {
        BigDecimal q = divideToIntegralValue(divisor);
        return subtract(q.multiply(divisor));
    }
    public BigDecimal divideToIntegralValue(BigDecimal divisor) {
        return divide(divisor, 0, RoundingMode.DOWN);
    }
    public BigDecimal[] divideAndRemainder(BigDecimal divisor) {
        BigDecimal q = divideToIntegralValue(divisor);
        return new BigDecimal[] {q, subtract(q.multiply(divisor))};
    }
    private static BigInteger roundDiv(BigInteger num, BigInteger den, RoundingMode mode) {
        BigInteger[] qr = num.divideAndRemainder(den);
        BigInteger q = qr[0], r = qr[1];
        if (r.signum() == 0) return q;
        int sign = num.signum() * den.signum();
        int cmpHalf = r.abs().shiftLeft(1).compareTo(den.abs());
        boolean up;
        switch (mode) {
            case UP: up = true; break;
            case DOWN: up = false; break;
            case CEILING: up = sign > 0; break;
            case FLOOR: up = sign < 0; break;
            case HALF_UP: up = cmpHalf >= 0; break;
            case HALF_DOWN: up = cmpHalf > 0; break;
            case HALF_EVEN: up = cmpHalf > 0 || (cmpHalf == 0 && q.testBit(0)); break;
            default: throw new ArithmeticException("Rounding necessary");
        }
        return up ? q.add(BigInteger.valueOf(sign)) : q;
    }
    public BigDecimal setScale(int newScale, RoundingMode roundingMode) {
        if (newScale >= scale) return new BigDecimal(intVal.multiply(tenPow(newScale - scale)), newScale);
        return new BigDecimal(roundDiv(intVal, tenPow(scale - newScale), roundingMode), newScale);
    }
    public BigDecimal setScale(int newScale, int roundingMode) { return setScale(newScale, RoundingMode.values()[roundingMode]); }
    public BigDecimal setScale(int newScale) { return setScale(newScale, RoundingMode.UNNECESSARY); }
    public BigDecimal round(MathContext mc) {
        int p = mc.getPrecision();
        if (p == 0 || precision() <= p) return this;
        return setScale(scale - (precision() - p), mc.getRoundingMode());
    }
    public BigDecimal negate() { return new BigDecimal(intVal.negate(), scale); }
    public BigDecimal abs() { return signum() < 0 ? negate() : this; }
    public BigDecimal plus() { return this; }
    public BigDecimal pow(int n) { return new BigDecimal(intVal.pow(n), scale * n); }
    public BigDecimal movePointLeft(int n) { return new BigDecimal(intVal, scale + n); }
    public BigDecimal movePointRight(int n) { return new BigDecimal(intVal, scale - n); }
    public BigDecimal scaleByPowerOfTen(int n) { return new BigDecimal(intVal, scale - n); }
    public BigDecimal stripTrailingZeros() {
        if (intVal.signum() == 0) return ZERO;
        return stripTrailingZerosKeepScale(Integer.MIN_VALUE);
    }
    public BigDecimal sqrt(MathContext mc) {
        if (signum() < 0) throw new ArithmeticException("Attempted square root of negative BigDecimal");
        int digits = Math.max(mc.getPrecision(), 16) + 2;
        BigInteger scaled = scaledTo(2 * digits);
        return new BigDecimal(scaled.sqrt(), digits).round(mc);
    }
    public int compareTo(BigDecimal val) {
        int s = Math.max(scale, val.scale);
        return scaledTo(s).compareTo(val.scaledTo(s));
    }
    public boolean equals(Object x) {
        if (!(x instanceof BigDecimal)) return false;
        BigDecimal d = (BigDecimal) x;
        return scale == d.scale && intVal.equals(d.intVal);
    }
    public BigDecimal min(BigDecimal val) { return compareTo(val) <= 0 ? this : val; }
    public BigDecimal max(BigDecimal val) { return compareTo(val) >= 0 ? this : val; }
    public int hashCode() { return 31 * intVal.hashCode() + scale; }
    public String toPlainString() {
        String digits = intVal.abs().toString();
        String sign = intVal.signum() < 0 ? "-" : "";
        if (scale <= 0) {
            StringBuilder sb = new StringBuilder(sign).append(digits);
            if (intVal.signum() != 0) for (int i = 0; i < -scale; i++) sb.append('0');
            return sb.toString();
        }
        if (digits.length() <= scale) {
            StringBuilder sb = new StringBuilder(sign).append("0.");
            for (int i = digits.length(); i < scale; i++) sb.append('0');
            return sb.append(digits).toString();
        }
        int p = digits.length() - scale;
        return sign + digits.substring(0, p) + "." + digits.substring(p);
    }
    public String toString() {
        long adjusted = -(long) scale + (intVal.abs().toString().length() - 1);
        if (scale >= 0 && adjusted >= -6) return toPlainString();
        String digits = intVal.abs().toString();
        StringBuilder sb = new StringBuilder();
        if (intVal.signum() < 0) sb.append('-');
        sb.append(digits.charAt(0));
        if (digits.length() > 1) sb.append('.').append(digits, 1, digits.length());
        sb.append('E');
        if (adjusted > 0) sb.append('+');
        sb.append(adjusted);
        return sb.toString();
    }
    public String toEngineeringString() { return toString(); }
    public BigInteger toBigInteger() { return scale <= 0 ? intVal.multiply(tenPow(-scale)) : intVal.divide(tenPow(scale)); }
    public BigInteger toBigIntegerExact() {
        BigDecimal s = stripTrailingZeros();
        if (s.scale > 0) throw new ArithmeticException("Rounding necessary");
        return toBigInteger();
    }
    public long longValue() { return toBigInteger().longValue(); }
    public int intValue() { return (int) longValue(); }
    public long longValueExact() { return toBigIntegerExact().longValueExact(); }
    public int intValueExact() { return toBigIntegerExact().intValueExact(); }
    public float floatValue() { return (float) doubleValue(); }
    public double doubleValue() { return Double.parseDouble(toString()); }
    public BigDecimal ulp() { return new BigDecimal(BigInteger.ONE, scale); }
}
