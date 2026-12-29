package com.locationsdk;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Full-trajectory regression test through the host JNI bridge: replays the same
 * synthetic 60 s dataset as the H5/WASM regression and asserts RMSE, CEP,
 * outlier-count and geofence-event gates.
 *
 * Usage: TrajectoryRegression <dataset.jsonl> <report.json>
 */
public final class TrajectoryRegression {
    private static final double LIMIT_RMSE = 5.0;
    private static final double LIMIT_MEAN = 4.2;
    private static final double LIMIT_CEP50 = 4.2;
    private static final double LIMIT_CEP95 = 8.5;
    private static final double LIMIT_MAX = 11.0;
    private static final double MIN_IMPROVEMENT = 70.0;
    private static final double MAX_EVENT_TIME_ERROR = 1.5;
    private static final int MIN_ACCEPTED = 75;
    private static final int MAX_HAMPEL_REJECTED = 5;

    private static final Pattern TYPE_RE = Pattern.compile("\"type\"\\s*:\\s*\"([^\"]+)\"");
    private static final Pattern SOURCE_RE = Pattern.compile("\"source\"\\s*:\\s*\"([^\"]+)\"");

    private static final class TruthPoint {
        final double t;
        final double east;
        final double north;

        TruthPoint(double t, double east, double north) {
            this.t = t;
            this.east = east;
            this.north = north;
        }
    }

    private static final class Measurement {
        final double t;
        final double lat;
        final double lon;
        final double accuracy;
        final double trust;
        final String source;
        final double east;
        final double north;

        Measurement(double t, double lat, double lon, double accuracy, double trust,
                    String source, double east, double north) {
            this.t = t;
            this.lat = lat;
            this.lon = lon;
            this.accuracy = accuracy;
            this.trust = trust;
            this.source = source;
            this.east = east;
            this.north = north;
        }
    }

    private static final class EventRecord {
        final String geofenceId;
        final int type;
        final String typeName;
        final double timestampS;
        final double signedDistanceM;
        final double insideProbability;

        EventRecord(String geofenceId, int type, double timestampS, double signedDistanceM,
                    double insideProbability) {
            this.geofenceId = geofenceId;
            this.type = type;
            this.typeName = type == 1 ? "entered" : type == 2 ? "exited" : "none";
            this.timestampS = timestampS;
            this.signedDistanceM = signedDistanceM;
            this.insideProbability = insideProbability;
        }
    }

    private static final class Stats {
        int count;
        double rmse2d;
        double meanError;
        double cep50;
        double cep95;
        double maxError;
        double biasEast;
        double biasNorth;
    }

    private static double findDouble(String line, String key) {
        Pattern p = Pattern.compile(
                "\"" + Pattern.quote(key) + "\"\\s*:\\s*(-?[0-9]+(?:\\.[0-9]+)?(?:[eE][-+]?[0-9]+)?)");
        Matcher m = p.matcher(line);
        if (!m.find()) {
            throw new IllegalArgumentException("missing numeric field '" + key + "' in: " + line);
        }
        return Double.parseDouble(m.group(1));
    }

    private static String findString(String line, Pattern pattern, String what) {
        Matcher m = pattern.matcher(line);
        if (!m.find()) {
            throw new IllegalArgumentException("missing " + what + " in: " + line);
        }
        return m.group(1);
    }

    private static int sourceCode(String source) {
        switch (source) {
            case "gnss":
                return 1;
            case "wifi":
                return 2;
            case "cell":
                return 3;
            case "bluetooth":
                return 4;
            case "pdr":
                return 5;
            case "fused":
                return 6;
            default:
                return 0;
        }
    }

    private static double percentile(double[] values, double p) {
        if (values.length == 0) return Double.NaN;
        double[] ordered = values.clone();
        Arrays.sort(ordered);
        if (p <= 0) return ordered[0];
        if (p >= 100) return ordered[ordered.length - 1];
        double rank = (ordered.length - 1) * p / 100.0;
        int lo = (int) Math.floor(rank);
        int hi = (int) Math.ceil(rank);
        if (lo == hi) return ordered[lo];
        double frac = rank - lo;
        return ordered[lo] * (1.0 - frac) + ordered[hi] * frac;
    }

    private static Stats evaluate(List<double[]> truthPts, List<double[]> estPts) {
        if (truthPts.size() != estPts.size()) {
            throw new IllegalArgumentException("truth/estimate size mismatch");
        }
        Stats stats = new Stats();
        int n = truthPts.size();
        stats.count = n;
        if (n == 0) return stats;
        double[] errors = new double[n];
        double sq = 0.0;
        double sumErr = 0.0;
        double biasE = 0.0;
        double biasN = 0.0;
        for (int i = 0; i < n; i++) {
            double de = estPts.get(i)[0] - truthPts.get(i)[0];
            double dn = estPts.get(i)[1] - truthPts.get(i)[1];
            double err = Math.hypot(de, dn);
            errors[i] = err;
            sq += err * err;
            sumErr += err;
            biasE += de;
            biasN += dn;
        }
        stats.rmse2d = Math.sqrt(sq / n);
        stats.meanError = sumErr / n;
        stats.cep50 = percentile(errors, 50.0);
        stats.cep95 = percentile(errors, 95.0);
        stats.maxError = Arrays.stream(errors).max().orElse(0.0);
        stats.biasEast = biasE / n;
        stats.biasNorth = biasN / n;
        return stats;
    }

    private static double[] interpTruth(List<TruthPoint> truth, double t) {
        if (truth.isEmpty()) return new double[]{0.0, 0.0};
        if (t <= truth.get(0).t) return new double[]{truth.get(0).east, truth.get(0).north};
        int last = truth.size() - 1;
        if (t >= truth.get(last).t) return new double[]{truth.get(last).east, truth.get(last).north};
        int lo = 0;
        int hi = last;
        while (hi - lo > 1) {
            int mid = (lo + hi) >>> 1;
            if (truth.get(mid).t <= t) lo = mid;
            else hi = mid;
        }
        TruthPoint a = truth.get(lo);
        TruthPoint b = truth.get(hi);
        double span = b.t - a.t;
        double frac = span <= 0 ? 0.0 : (t - a.t) / span;
        return new double[]{a.east + frac * (b.east - a.east), a.north + frac * (b.north - a.north)};
    }

    private static String statsJson(Stats s) {
        return String.format(Locale.ROOT,
                "{\n"
                        + "      \"count\": %d,\n"
                        + "      \"rmse2d\": %.12f,\n"
                        + "      \"meanError\": %.12f,\n"
                        + "      \"cep50\": %.12f,\n"
                        + "      \"cep95\": %.12f,\n"
                        + "      \"maxError\": %.12f,\n"
                        + "      \"biasEast\": %.12f,\n"
                        + "      \"biasNorth\": %.12f\n"
                        + "    }",
                s.count, s.rmse2d, s.meanError, s.cep50, s.cep95, s.maxError, s.biasEast, s.biasNorth);
    }

    public static void main(String[] args) throws Exception {
        if (args.length < 2) {
            System.err.println("usage: TrajectoryRegression <dataset.jsonl> <report.json>");
            System.exit(2);
        }
        String datasetPath = args[0];
        String reportPath = args[1];

        List<String> lines = Files.readAllLines(Paths.get(datasetPath), StandardCharsets.UTF_8);
        List<TruthPoint> truth = new ArrayList<>();
        List<Measurement> measurements = new ArrayList<>();
        double lat0 = 0.0;
        double lon0 = 0.0;
        double alt0 = 0.0;
        boolean haveOrigin = false;

        for (String rawLine : lines) {
            String line = rawLine.trim();
            if (line.isEmpty()) continue;
            String type = findString(line, TYPE_RE, "type");
            if ("meta".equals(type)) {
                lat0 = findDouble(line, "lat");
                lon0 = findDouble(line, "lon");
                alt0 = findDouble(line, "alt");
                haveOrigin = true;
            } else if ("truth".equals(type)) {
                truth.add(new TruthPoint(findDouble(line, "t"), findDouble(line, "east_m"),
                        findDouble(line, "north_m")));
            } else if ("measurement".equals(type)) {
                measurements.add(new Measurement(
                        findDouble(line, "t"),
                        findDouble(line, "lat"),
                        findDouble(line, "lon"),
                        findDouble(line, "accuracy_m"),
                        findDouble(line, "trust"),
                        findString(line, SOURCE_RE, "source"),
                        findDouble(line, "east_m"),
                        findDouble(line, "north_m")));
            }
        }
        if (!haveOrigin) throw new IllegalStateException("dataset meta.origin missing");
        truth.sort(Comparator.comparingDouble(p -> p.t));
        measurements.sort(Comparator.comparingDouble(m -> m.t));
        if (truth.isEmpty() || measurements.isEmpty()) {
            throw new IllegalStateException("dataset has no truth or measurements");
        }

        System.loadLibrary("location_sdk_jni");
        long engine = NativeEngine.nativeCreate(lat0, lon0, alt0);
        if (engine == 0L) throw new AssertionError("nativeCreate returned null handle");
        if (!NativeEngine.nativeAddCircleFence(engine, "circle", 0.0, 0.0, 20.0, 0L, 0L, 2.0, 2.0)) {
            throw new AssertionError("failed to add circle geofence");
        }

        List<double[]> acceptedTruth = new ArrayList<>();
        List<double[]> acceptedEst = new ArrayList<>();
        Map<Integer, Integer> rejectedByReason = new HashMap<>();
        List<EventRecord> events = new ArrayList<>();
        int estimates = 0;
        try {
            for (Measurement m : measurements) {
                estimates++;
                double[] est = NativeEngine.nativeIngest(engine, m.t, m.lat, m.lon, alt0, m.accuracy,
                        sourceCode(m.source), m.trust);
                if (est[6] == 1.0) {
                    acceptedTruth.add(interpTruth(truth, m.t));
                    acceptedEst.add(new double[]{est[1], est[2]});
                } else {
                    int reason = (int) Math.round(est[7]);
                    rejectedByReason.merge(reason, 1, Integer::sum);
                }
                String[] holder = new String[1];
                while (true) {
                    double[] ev = NativeEngine.nativePollEvent(engine, holder);
                    if (ev[0] == 0.0) break;
                    events.add(new EventRecord(holder[0] == null ? "" : holder[0],
                            (int) Math.round(ev[0]), ev[1] / 1000.0, ev[4], ev[5]));
                }
            }
        } finally {
            NativeEngine.nativeDestroy(engine);
        }

        Stats filtered = evaluate(acceptedTruth, acceptedEst);
        List<double[]> gnssTruth = new ArrayList<>();
        List<double[]> gnssEst = new ArrayList<>();
        for (Measurement m : measurements) {
            if ("gnss".equals(m.source)) {
                gnssTruth.add(interpTruth(truth, m.t));
                gnssEst.add(new double[]{m.east, m.north});
            }
        }
        Stats rawGnss = evaluate(gnssTruth, gnssEst);
        double improvement = rawGnss.rmse2d > 0 ? (1.0 - filtered.rmse2d / rawGnss.rmse2d) * 100.0 : 0.0;

        StringBuilder rejectedJson = new StringBuilder("{");
        List<Integer> reasons = new ArrayList<>(rejectedByReason.keySet());
        reasons.sort(Integer::compareTo);
        for (int i = 0; i < reasons.size(); i++) {
            if (i > 0) rejectedJson.append(", ");
            rejectedJson.append('"').append(reasons.get(i)).append("\": ").append(rejectedByReason.get(reasons.get(i)));
        }
        rejectedJson.append('}');

        StringBuilder eventsJson = new StringBuilder("[");
        for (int i = 0; i < events.size(); i++) {
            EventRecord ev = events.get(i);
            if (i > 0) eventsJson.append(", ");
            eventsJson.append(String.format(Locale.ROOT,
                    "{\"geofenceId\": \"%s\", \"type\": %d, \"typeName\": \"%s\", \"timestampS\": %.3f, "
                            + "\"signedDistanceM\": %.6f, \"insideProbability\": %.6f}",
                    ev.geofenceId, ev.type, ev.typeName, ev.timestampS, ev.signedDistanceM, ev.insideProbability));
        }
        eventsJson.append(']');

        String report = String.format(Locale.ROOT,
                "{\n"
                        + "  \"module\": \"android/src/main/cpp/location_sdk_jni.cpp\",\n"
                        + "  \"dataset\": \"%s\",\n"
                        + "  \"counts\": {\n"
                        + "    \"measurements\": %d,\n"
                        + "    \"estimates\": %d,\n"
                        + "    \"accepted\": %d,\n"
                        + "    \"rejectedByReason\": %s,\n"
                        + "    \"events\": %d\n"
                        + "  },\n"
                        + "  \"filtered\": %s,\n"
                        + "  \"rawGnss\": %s,\n"
                        + "  \"improvementRmsePercent\": %.12f,\n"
                        + "  \"geofenceEvents\": %s,\n"
                        + "  \"limits\": {\"rmse2d\": %.1f, \"meanError\": %.1f, \"cep50\": %.1f, \"cep95\": %.1f, "
                        + "\"maxError\": %.1f, \"minImprovementRmsePercent\": %.1f, \"maxEventTimeErrorS\": %.1f, "
                        + "\"minAccepted\": %d, \"maxHampelRejected\": %d}\n"
                        + "}\n",
                datasetPath, measurements.size(), estimates, filtered.count, rejectedJson, events.size(),
                statsJson(filtered), statsJson(rawGnss), improvement, eventsJson,
                LIMIT_RMSE, LIMIT_MEAN, LIMIT_CEP50, LIMIT_CEP95, LIMIT_MAX, MIN_IMPROVEMENT,
                MAX_EVENT_TIME_ERROR, MIN_ACCEPTED, MAX_HAMPEL_REJECTED);

        Path reportFile = Paths.get(reportPath).toAbsolutePath();
        if (reportFile.getParent() != null) {
            Files.createDirectories(reportFile.getParent());
        }
        Files.write(reportFile, report.getBytes(StandardCharsets.UTF_8));
        System.out.print(report);

        List<String> failures = new ArrayList<>();
        if (filtered.count < MIN_ACCEPTED) {
            failures.add("too few accepted estimates: " + filtered.count + "/" + measurements.size());
        }
        if (rejectedByReason.getOrDefault(2, 0) != 6) {
            failures.add("expected 6 invalid_accuracy rejections, got " + rejectedByReason.getOrDefault(2, 0));
        }
        if (rejectedByReason.getOrDefault(3, 0) != 1) {
            failures.add("expected 1 implied_speed rejection, got " + rejectedByReason.getOrDefault(3, 0));
        }
        if (rejectedByReason.getOrDefault(5, 0) > MAX_HAMPEL_REJECTED) {
            failures.add("too many Hampel rejections: " + rejectedByReason.getOrDefault(5, 0));
        }
        if (filtered.rmse2d > LIMIT_RMSE) {
            failures.add(String.format(Locale.ROOT, "RMSE %.3f m > %.1f m", filtered.rmse2d, LIMIT_RMSE));
        }
        if (filtered.meanError > LIMIT_MEAN) {
            failures.add(String.format(Locale.ROOT, "mean error %.3f m > %.1f m", filtered.meanError, LIMIT_MEAN));
        }
        if (filtered.cep50 > LIMIT_CEP50) {
            failures.add(String.format(Locale.ROOT, "CEP50 %.3f m > %.1f m", filtered.cep50, LIMIT_CEP50));
        }
        if (filtered.cep95 > LIMIT_CEP95) {
            failures.add(String.format(Locale.ROOT, "CEP95 %.3f m > %.1f m", filtered.cep95, LIMIT_CEP95));
        }
        if (filtered.maxError > LIMIT_MAX) {
            failures.add(String.format(Locale.ROOT, "max error %.3f m > %.1f m", filtered.maxError, LIMIT_MAX));
        }
        if (improvement < MIN_IMPROVEMENT) {
            failures.add(String.format(Locale.ROOT, "RMSE improvement %.1f%% < %.1f%%", improvement, MIN_IMPROVEMENT));
        }
        if (events.size() != 2) {
            failures.add("expected 2 geofence events, got " + events.size());
        } else {
            checkEvent(failures, 0, events.get(0), "circle", 1, 22.0, MAX_EVENT_TIME_ERROR);
            checkEvent(failures, 1, events.get(1), "circle", 2, 32.1, MAX_EVENT_TIME_ERROR);
        }
        if (!failures.isEmpty()) {
            for (String message : failures) {
                System.err.println("REGRESSION FAIL: " + message);
            }
            System.exit(1);
        }
        System.out.println("Android JNI trajectory regression PASSED");
    }

    private static void checkEvent(List<String> failures, int index, EventRecord actual,
                                   String expectedId, int expectedType, double expectedTs, double tolerance) {
        if (!expectedId.equals(actual.geofenceId)) {
            failures.add("event[" + index + "] id " + actual.geofenceId + " != " + expectedId);
        }
        if (actual.type != expectedType) {
            failures.add("event[" + index + "] type " + actual.type + " != " + expectedType);
        }
        double dt = Math.abs(actual.timestampS - expectedTs);
        if (dt > tolerance) {
            failures.add(String.format(Locale.ROOT,
                    "event[%d] (%s) timestamp %.3fs differs from %.1fs by %.3fs",
                    index, actual.typeName, actual.timestampS, expectedTs, dt));
        }
    }
}