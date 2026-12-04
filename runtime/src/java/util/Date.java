package java.util;

public class Date implements java.io.Serializable, Cloneable, Comparable<Date> {
    private long fastTime;
    public Date() { this(System.currentTimeMillis()); }
    public Date(long date) { fastTime = date; }
    public long getTime() { return fastTime; }
    public void setTime(long time) { fastTime = time; }
    public boolean before(Date when) { return fastTime < when.fastTime; }
    public boolean after(Date when) { return fastTime > when.fastTime; }
    public boolean equals(Object obj) { return obj instanceof Date && getTime() == ((Date) obj).getTime(); }
    public int compareTo(Date anotherDate) { return Long.compare(fastTime, anotherDate.fastTime); }
    public int hashCode() { return (int) fastTime ^ (int) (fastTime >> 32); }
    public Object clone() { return new Date(fastTime); }
    public String toString() {
        long secs = Math.floorDiv(fastTime, 1000L);
        long days = Math.floorDiv(secs, 86400L);
        long rem = secs - days * 86400L;
        /* civil from days (Howard Hinnant) */
        long z = days + 719468;
        long era = Math.floorDiv(z, 146097);
        long doe = z - era * 146097;
        long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        long y = yoe + era * 400;
        long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        long mp = (5 * doy + 2) / 153;
        long d = doy - (153 * mp + 2) / 5 + 1;
        long m = mp < 10 ? mp + 3 : mp - 9;
        if (m <= 2) y++;
        String[] months = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        String[] wd = {"Thu", "Fri", "Sat", "Sun", "Mon", "Tue", "Wed"};
        return wd[(int) Math.floorMod(days, 7L)] + " " + months[(int) m - 1] + " " + (d < 10 ? "0" : "") + d + " "
            + two(rem / 3600) + ":" + two((rem / 60) % 60) + ":" + two(rem % 60) + " UTC " + y;
    }
    private static String two(long v) { return v < 10 ? "0" + v : String.valueOf(v); }
}
