import java.util.Scanner;

public class Main {
    public static void main(String[] args) {
        Scanner in = new Scanner(System.in);
        System.out.print("Name? ");
        String name = in.nextLine();
        System.out.print("Age? ");
        int age = in.nextInt();
        Greeter g = new Greeter(name);
        System.out.println(g.greet());
        System.out.println("In 10 years: " + Util.addYears(age, 10));
        System.out.println("Shout: " + Util.shout(name));
    }
}
