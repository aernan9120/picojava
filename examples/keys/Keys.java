import picocalc.Keyboard;

/** Shows raw key events. ESC quits. */
public class Keys {
    public static void main(String[] args) {
        System.out.println("Press keys (ESC to quit)");
        for (;;) {
            int ev = Keyboard.read();
            int code = Keyboard.code(ev);
            System.out.printf("code=0x%02X char=%s mods=%s%s%s%n", code,
                code >= 32 && code < 127 ? "'" + (char) code + "'" : "-",
                (ev & Keyboard.MOD_CTRL) != 0 ? "CTRL " : "", (ev & Keyboard.MOD_SHIFT) != 0 ? "SHIFT " : "",
                (ev & Keyboard.MOD_ALT) != 0 ? "ALT" : "");
            if (code == Keyboard.ESC) break;
        }
    }
}
