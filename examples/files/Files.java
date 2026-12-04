import java.io.*;
import java.util.*;

/** Lists the SD card root, writes and reads back a file. */
public class Files {
    public static void main(String[] args) throws IOException {
        File root = new File("/");
        System.out.println("SD card: " + root.getFreeSpace() / (1024 * 1024) + " MB free");
        String[] names = root.list();
        Arrays.sort(names);
        for (String n : names) {
            File f = new File(root, n);
            System.out.println((f.isDirectory() ? "[dir] " : "      ") + n + (f.isFile() ? "  " + f.length() + " bytes" : ""));
        }
        File test = new File(System.getProperty("user.dir"), "hello.txt");
        try (PrintWriter w = new PrintWriter(new FileWriter(test, true))) {
            w.println("Written by Java at uptime " + picocalc.Sys.uptimeMillis() + " ms");
        }
        System.out.println("\nContents of " + test.getPath() + ":");
        try (BufferedReader r = new BufferedReader(new FileReader(test))) {
            String line;
            while ((line = r.readLine()) != null) System.out.println("  " + line);
        }
    }
}
