public class Hello {
    public static void main(String[] args) {
        System.out.println("Hello from Java on the PicoCalc!");
        System.out.println("java.version = " + System.getProperty("java.version"));
        System.out.println("os.name      = " + System.getProperty("os.name"));
        Runtime rt = Runtime.getRuntime();
        System.out.println("heap free    = " + rt.freeMemory() / 1024 + " KB of " + rt.totalMemory() / 1024 + " KB");
        System.out.println("PSRAM        = " + picocalc.Sys.psramSize() / 1024 + " KB");
        System.out.print("What is your name? ");
        java.util.Scanner sc = new java.util.Scanner(System.in);
        String name = sc.nextLine();
        System.out.println("\033[92mNice to meet you, " + name + "!\033[0m");
        long t0 = System.currentTimeMillis();
        long sum = 0;
        for (int i = 0; i < 1_000_000; i++) sum += i % 7;
        System.out.println("1M loop iterations: " + (System.currentTimeMillis() - t0) + " ms (sum " + sum + ")");
    }
}
