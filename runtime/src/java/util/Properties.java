package java.util;

import java.io.*;

public class Properties extends Hashtable<Object, Object> {
    protected Properties defaults;
    public Properties() {}
    public Properties(Properties defaults) { this.defaults = defaults; }
    public synchronized Object setProperty(String key, String value) { return put(key, value); }
    public String getProperty(String key) {
        Object oval = get(key);
        String sval = (oval instanceof String) ? (String) oval : null;
        return ((sval == null) && (defaults != null)) ? defaults.getProperty(key) : sval;
    }
    public String getProperty(String key, String defaultValue) {
        String val = getProperty(key);
        return (val == null) ? defaultValue : val;
    }
    public Set<String> stringPropertyNames() {
        Set<String> s = new TreeSet<>();
        for (Object k : keySet()) if (k instanceof String) s.add((String) k);
        if (defaults != null) s.addAll(defaults.stringPropertyNames());
        return s;
    }
    public Enumeration<?> propertyNames() { return Collections.enumeration(stringPropertyNames()); }
    public synchronized void load(InputStream in) throws IOException { load(new InputStreamReader(in, "ISO-8859-1")); }
    public synchronized void load(Reader reader) throws IOException {
        BufferedReader br = new BufferedReader(reader);
        String line;
        StringBuilder cont = null;
        while ((line = br.readLine()) != null) {
            line = line.trim();
            if (cont != null) {
                cont.append(line);
                line = cont.toString();
                cont = null;
            }
            if (line.isEmpty() || line.charAt(0) == '#' || line.charAt(0) == '!') continue;
            if (line.endsWith("\\")) {
                cont = new StringBuilder(line.substring(0, line.length() - 1));
                continue;
            }
            int sep = -1;
            for (int i = 0; i < line.length(); i++) {
                char c = line.charAt(i);
                if (c == '\\') { i++; continue; }
                if (c == '=' || c == ':' || c == ' ' || c == '\t') { sep = i; break; }
            }
            String key, value;
            if (sep < 0) { key = line; value = ""; }
            else {
                key = line.substring(0, sep).trim();
                value = line.substring(sep + 1).trim();
                if (!value.isEmpty() && (value.charAt(0) == '=' || value.charAt(0) == ':')) value = value.substring(1).trim();
            }
            put(unescape(key), unescape(value));
        }
    }
    private static String unescape(String s) {
        if (s.indexOf('\\') < 0) return s;
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c == '\\' && i + 1 < s.length()) {
                char n = s.charAt(++i);
                switch (n) {
                    case 'n': sb.append('\n'); break;
                    case 't': sb.append('\t'); break;
                    case 'r': sb.append('\r'); break;
                    case 'u': sb.append((char) Integer.parseInt(s.substring(i + 1, i + 5), 16)); i += 4; break;
                    default: sb.append(n);
                }
            } else sb.append(c);
        }
        return sb.toString();
    }
    public void store(OutputStream out, String comments) throws IOException { store(new OutputStreamWriter(out, "ISO-8859-1"), comments); }
    public void store(Writer writer, String comments) throws IOException {
        BufferedWriter bw = new BufferedWriter(writer);
        if (comments != null) { bw.write("#" + comments); bw.newLine(); }
        bw.write("#" + new Date().toString());
        bw.newLine();
        for (Map.Entry<Object, Object> e : entrySet()) {
            bw.write(escape(String.valueOf(e.getKey()), true) + "=" + escape(String.valueOf(e.getValue()), false));
            bw.newLine();
        }
        bw.flush();
    }
    private static String escape(String s, boolean key) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            switch (c) {
                case '\\': sb.append("\\\\"); break;
                case '\n': sb.append("\\n"); break;
                case '\t': sb.append("\\t"); break;
                case '\r': sb.append("\\r"); break;
                case '=': case ':': case '#': case '!': sb.append('\\').append(c); break;
                case ' ': if (key || i == 0) sb.append('\\'); sb.append(c); break;
                default: sb.append(c);
            }
        }
        return sb.toString();
    }
    public void list(PrintStream out) {
        out.println("-- listing properties --");
        for (Map.Entry<Object, Object> e : entrySet()) out.println(e.getKey() + "=" + e.getValue());
    }
}
