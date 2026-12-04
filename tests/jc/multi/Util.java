public class Util {
    static int addYears(int age, int n) { return age + n; }
    static String shout(String s) { return s.toUpperCase() + "!"; }
}

class Greeter {
    private final String who;
    Greeter(String who) { this.who = who; }
    String greet() { return "Hello, " + who + "!"; }
}
