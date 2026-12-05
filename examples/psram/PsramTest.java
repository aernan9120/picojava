import picocalc.PSRAM;

/** Checks the PicoCalc's PSRAM through picocalc.PSRAM and measures its speed. */
public class PsramTest {
    static int passed, failed;

    static void check(String name, boolean ok) {
        if (ok) passed++;
        else { failed++; System.out.println("FAIL: " + name); }
    }

    public static void main(String[] args) {
        int size = PSRAM.size();
        System.out.println("PSRAM size: " + size / 1024 + " KB");
        if (size == 0) { System.out.println("No PSRAM found."); return; }

        // bytes
        byte[] b = new byte[300];
        for (int i = 0; i < b.length; i++) b[i] = (byte) (i * 7 + 3);
        PSRAM.write(1000, b);                 // crosses a 1 KB page boundary
        byte[] b2 = new byte[300];
        PSRAM.read(1000, b2);
        boolean same = true;
        for (int i = 0; i < b.length; i++) if (b[i] != b2[i]) same = false;
        check("byte[] round trip", same);

        // offsets
        byte[] part = new byte[10];
        PSRAM.read(1000 + 5, part, 2, 6);
        check("byte[] with offset", part[2] == b[5] && part[7] == b[10] && part[0] == 0 && part[8] == 0);

        // shorts and ints
        short[] s = {1, -2, 12345, (short) 0xF800};
        PSRAM.write(5000, s);
        short[] s2 = new short[4];
        PSRAM.read(5000, s2);
        check("short[] round trip", s2[0] == 1 && s2[1] == -2 && s2[2] == 12345 && s2[3] == (short) 0xF800);
        int[] n = {0x12345678, -1, 0, Integer.MIN_VALUE};
        PSRAM.write(6000, n);
        int[] n2 = new int[4];
        PSRAM.read(6000, n2);
        check("int[] round trip", n2[0] == 0x12345678 && n2[1] == -1 && n2[2] == 0 && n2[3] == Integer.MIN_VALUE);
        check("little-endian layout", PSRAM.readByte(6000) == 0x78 && PSRAM.readByte(6003) == 0x12);
        PSRAM.writeInt(size - 4, 42);
        check("last int", PSRAM.readInt(size - 4) == 42);
        PSRAM.fill(7000, 2000, 0xAB);
        check("fill", PSRAM.readByte(7000) == 0xAB && PSRAM.readByte(8999) == 0xAB);

        // errors
        try { PSRAM.read(size - 2, new byte[4]); check("read past end throws", false); }
        catch (IndexOutOfBoundsException e) { check("read past end throws", true); }
        try { PSRAM.read(0, new byte[4], 2, 4); check("bad offset throws", false); }
        catch (ArrayIndexOutOfBoundsException e) { check("bad offset throws", true); }

        // 1 MB pattern at the top of the chip, then speed
        byte[] buf = new byte[4096];
        int base = size - (1 << 20);
        long t0 = System.currentTimeMillis();
        for (int blk = 0; blk < 256; blk++) {
            for (int i = 0; i < buf.length; i++) buf[i] = (byte) (blk ^ i ^ (i >> 8));
            PSRAM.write(base + blk * 4096, buf);
        }
        long t1 = System.currentTimeMillis();
        boolean all = true;
        for (int blk = 0; blk < 256 && all; blk++) {
            PSRAM.read(base + blk * 4096, buf);
            for (int i = 0; i < buf.length; i++) if (buf[i] != (byte) (blk ^ i ^ (i >> 8))) { all = false; break; }
        }
        long t2 = System.currentTimeMillis();
        check("1 MB pattern", all);
        System.out.println("write 1 MB: " + (t1 - t0) + " ms, read+verify 1 MB: " + (t2 - t1) + " ms");

        System.out.println("passed=" + passed + " failed=" + failed);
        System.out.println(failed == 0 ? "PSRAM OK" : "PSRAM PROBLEMS");
    }
}
