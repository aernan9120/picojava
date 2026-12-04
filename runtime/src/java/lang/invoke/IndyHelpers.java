package java.lang.invoke;

/* Helpers invoked by the VM for invokedynamic call sites. */
final class IndyHelpers {
    private IndyHelpers() {}

    static String concat(String recipe, Object[] constants, Object[] args) {
        StringBuilder sb = new StringBuilder(recipe.length() + 16 * args.length);
        int ai = 0, ci = 0;
        for (int i = 0; i < recipe.length(); i++) {
            char c = recipe.charAt(i);
            if (c == '\u0001') sb.append(String.valueOf(args[ai++]));
            else if (c == '\u0002') sb.append(String.valueOf(constants[ci++]));
            else sb.append(c);
        }
        return sb.toString();
    }

    static String recordToString(Object rec, String names, Object[] values) {
        StringBuilder sb = new StringBuilder();
        sb.append(rec.getClass().getSimpleName()).append('[');
        String[] n = names.isEmpty() ? new String[0] : names.split(";");
        for (int i = 0; i < values.length; i++) {
            if (i > 0) sb.append(", ");
            sb.append(i < n.length ? n[i] : "?").append('=').append(values[i]);
        }
        return sb.append(']').toString();
    }

    static int recordHashCode(Object[] values) {
        int h = 0;
        for (Object v : values) h = 31 * h + (v == null ? 0 : v.hashCode());
        return h;
    }

    static boolean recordEquals(Object a, Object b, Object[] va, Object[] vb) {
        if (a == b) return true;
        if (vb == null) return false;
        for (int i = 0; i < va.length; i++)
            if (!java.util.Objects.equals(va[i], vb[i])) return false;
        return true;
    }
}
