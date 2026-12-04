public class Hello {
    public static void main(String[] args) {
        System.out.println("Hello, PicoCalc!");
        int s = 0;
        for (int i = 0; i < 10; i++) s += i;
        System.out.println("sum=" + s + " pi=" + Math.PI + " f=" + 1.5f + " l=" + 123456789012L);
    }
}
