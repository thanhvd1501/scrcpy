import com.genymobile.scrcpy.Options;

/** Exercise Options from a chosen compiled server, even an unmodified ancestor. */
public final class VersionPeer {
    public static void main(String[] args) {
        try {
            Options.parse(args);
            System.out.println("accepted");
        } catch (IllegalArgumentException mismatch) {
            System.out.println("rejected: " + mismatch.getMessage());
            System.exit(3);
        }
    }
}
