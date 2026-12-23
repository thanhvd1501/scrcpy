import com.genymobile.scrcpy.video.AdaptiveBitrate;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.util.Map;
import java.util.TreeMap;

/** Numeric-only stdin from replay_policy.py. Uses the real policy, never a codec. */
public final class ReplayPolicy {
    public static void main(String[] args) throws Exception {
        int initial = Integer.parseInt(args[0]);
        boolean key = Boolean.parseBoolean(args[1]);
        AdaptiveBitrate policy = null;
        long lastEpoch = -1;
        int samples = 0, windows = 0, changes = 0, floor = initial;
        Map<String, Integer> counts = new TreeMap<>();
        BufferedReader in = new BufferedReader(new InputStreamReader(System.in, "US-ASCII"));
        for (String line; (line = in.readLine()) != null;) {
            String[] fields = line.split(" ");
            long epoch = Long.parseLong(fields[0]);
            if (lastEpoch != epoch) {
                policy = new AdaptiveBitrate(AdaptiveBitrate.Mode.OBSERVE, initial);
                lastEpoch = epoch;
            }
            AdaptiveBitrate.Window w = policy.sample(Long.parseLong(fields[1]), Long.parseLong(fields[2]), Integer.parseInt(fields[3]), key);
            samples++;
            if (w == null) {
                continue;
            }
            int before = policy.getRate();
            AdaptiveBitrate.Decision d = policy.evaluate(w);
            counts.merge(d.reason, 1, Integer::sum);
            windows++;
            if (d.target != before) {
                changes++;
                floor = Math.min(floor, d.target);
            }
        }
        System.out.println(samples + " " + windows + " " + changes + " " + floor);
        for (Map.Entry<String, Integer> e : counts.entrySet()) {
            System.out.println(e.getKey() + " " + e.getValue());
        }
    }
}
