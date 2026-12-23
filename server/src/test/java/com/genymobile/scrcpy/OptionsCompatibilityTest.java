package com.genymobile.scrcpy;

import com.genymobile.scrcpy.video.AdaptiveBitrate;
import org.junit.Assert;
import org.junit.Test;

public class OptionsCompatibilityTest {
    @Test
    public void testLegacyFixedAndOptInVersion() {
        String version = BuildConfig.VERSION_NAME;
        Options fixed = Options.parse(version);
        Assert.assertEquals(AdaptiveBitrate.Mode.OFF, fixed.getAdaptiveBitRate());
        Assert.assertEquals(8000000, fixed.getVideoBitRate());
        Assert.assertEquals(AdaptiveBitrate.Mode.OBSERVE,
                Options.parse(version + "-adb-adaptive-v1", "adaptive_bit_rate=observe", "control=false").getAdaptiveBitRate());
    }

    @Test
    public void testVersionAndModeMismatch() {
        String version = BuildConfig.VERSION_NAME;
        String[][] invalid = {
            {version, "adaptive_bit_rate=apply"},
            {version + "-adb-adaptive-v1"},
            {version + "-adb-adaptive-v2", "adaptive_bit_rate=observe"},
            {version + "-adb-adaptive-v1", "adaptive_bit_rate=apply", "video=false"},
        };
        for (String[] args : invalid) {
            try {
                Options.parse(args);
                Assert.fail("Incompatible configuration accepted");
            } catch (IllegalArgumentException expected) {
                // Reject rather than silently changing requested transport mode.
            }
        }
    }
}
