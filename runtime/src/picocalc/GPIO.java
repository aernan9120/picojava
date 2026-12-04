package picocalc;

/** Spare GPIO pins on the PicoCalc headers (pins used by the board are refused). */
public final class GPIO {
    private GPIO() {}
    public static final int INPUT = 0, OUTPUT = 1, INPUT_PULLUP = 2, INPUT_PULLDOWN = 3;
    public static native void mode(int pin, int mode);
    public static native void write(int pin, int value);
    public static native int read(int pin);
    /** Read an ADC channel (12-bit raw value). */
    public static native int adc(int channel);
}
