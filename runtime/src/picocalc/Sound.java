package picocalc;

/** Square-wave tones and 8-bit PCM playback on the PicoCalc speakers. */
public final class Sound {
    private Sound() {}
    public static final int LEFT = 0, RIGHT = 1, BOTH = 2;
    /** Start a tone (non-blocking). hz = 0 stops. ms = 0 plays until stopped. */
    public static native void tone(int channel, int hz, int ms);
    /** Play unsigned 8-bit mono samples at the given rate (blocking). */
    public static native void play8(byte[] samples, int rate);
    public static void tone(int hz, int ms) { tone(BOTH, hz, ms); }
    public static void stop() { tone(BOTH, 0, 0); }
    public static void beep() { tone(BOTH, 1000, 80); }
    /** Play a tone and wait for it to finish. */
    public static void play(int hz, int ms) throws InterruptedException {
        tone(BOTH, hz, ms);
        Thread.sleep(ms);
    }
}
