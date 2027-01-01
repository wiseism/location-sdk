package com.locationsdk.demo;

import android.content.Context;
import android.location.Address;
import android.location.Geocoder;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Pattern;

/**
 * Best-effort offline/online reverse geocoding for the attendance demo.
 *
 * Order: Android system Geocoder -> OpenStreetMap Nominatim -> BigDataCloud.
 * Callback is always delivered on the main thread; `resolved=false` means all
 * providers failed and the caller should fall back to WGS-84 coordinates.
 */
final class AddressResolver {
    interface Callback {
        void onResult(String address, boolean resolved);
    }

    private static final int HTTP_TIMEOUT_MS = 1500;
    private static final int MAX_ADDRESS_CHARS = 160;
    private static final double GRID_SCALE = 2000.0; // 0.0005 degree ~= 55 m grid
    private static final long CACHE_TTL_MS = 30L * 60L * 1000L;
    private static final long FAILURE_RETRY_MS = 30L * 1000L;
    private static final int CACHE_MAX_ENTRIES = 128;
    private static final long MIN_REQUEST_INTERVAL_MS = 1100L;
    private static final Object LOCK = new Object();
    private static final LinkedHashMap<String, CacheEntry> CACHE =
            new LinkedHashMap<String, CacheEntry>(32, 0.75f, true) {
                @Override
                protected boolean removeEldestEntry(Map.Entry<String, CacheEntry> eldest) {
                    return size() > CACHE_MAX_ENTRIES;
                }
            };
    private static final Map<String, List<Callback>> IN_FLIGHT = new HashMap<>();
    private static long nextRequestAllowedMs = 0L;
    private static final Handler MAIN_HANDLER = new Handler(Looper.getMainLooper());
    private static final Pattern COORDINATE_PATTERN = Pattern.compile(
            "^\\s*-?\\d+(?:\\.\\d+)?\\s*,\\s*-?\\d+(?:\\.\\d+)?\\s*$");

    private static final class CacheEntry {
        final String address;
        final boolean resolved;
        final long storedAtMs;

        CacheEntry(String address, boolean resolved, long storedAtMs) {
            this.address = address;
            this.resolved = resolved;
            this.storedAtMs = storedAtMs;
        }
    }

    private AddressResolver() {}

    static void resolve(final Context context, final double latitude, final double longitude,
            final Callback callback) {
        if (callback == null) {
            return;
        }
        final String key = gridKey(latitude, longitude);
        final long now = System.currentTimeMillis();
        synchronized (LOCK) {
            CacheEntry cached = CACHE.get(key);
            if (cached != null) {
                final long age = now - cached.storedAtMs;
                if (age <= CACHE_TTL_MS && (cached.resolved || age <= FAILURE_RETRY_MS)) {
                    final String cachedAddress = cached.address;
                    final boolean cachedResolved = cached.resolved;
                    MAIN_HANDLER.post(new Runnable() {
                        @Override
                        public void run() {
                            callback.onResult(cachedAddress, cachedResolved);
                        }
                    });
                    return;
                }
                CACHE.remove(key);
            }
            List<Callback> waiters = IN_FLIGHT.get(key);
            if (waiters != null) {
                waiters.add(callback);
                return;
            }
            waiters = new ArrayList<>();
            waiters.add(callback);
            IN_FLIGHT.put(key, waiters);
        }
        final Context appContext = context == null ? null : context.getApplicationContext();
        Thread thread = new Thread(new Runnable() {
            @Override
            public void run() {
                String address = null;
                try {
                    if (appContext != null) {
                        address = resolveWithGeocoder(appContext, latitude, longitude);
                    }
                    if (TextUtils.isEmpty(address)) {
                        throttleNetworkCall();
                        address = resolveWithNominatim(latitude, longitude);
                    }
                    if (TextUtils.isEmpty(address)) {
                        throttleNetworkCall();
                        address = resolveWithBigDataCloud(latitude, longitude);
                    }
                } catch (Throwable ignored) {
                    address = null;
                }
                final String finalAddress = cleanAddress(address);
                final boolean resolved = finalAddress != null;
                List<Callback> callbacks;
                synchronized (LOCK) {
                    CACHE.put(key, new CacheEntry(finalAddress, resolved, System.currentTimeMillis()));
                    callbacks = IN_FLIGHT.remove(key);
                }
                if (callbacks == null) {
                    callbacks = new ArrayList<>();
                }
                for (final Callback waiter : callbacks) {
                    MAIN_HANDLER.post(new Runnable() {
                        @Override
                        public void run() {
                            waiter.onResult(finalAddress, resolved);
                        }
                    });
                }
            }
        }, "attendance-address-resolver");
        thread.setDaemon(true);
        thread.start();
    }

    private static String gridKey(double latitude, double longitude) {
        long latCell = Math.round(latitude * GRID_SCALE);
        long lonCell = Math.round(longitude * GRID_SCALE);
        return latCell + ":" + lonCell;
    }

    private static void throttleNetworkCall() {
        while (true) {
            long waitMs;
            synchronized (LOCK) {
                long now = System.currentTimeMillis();
                if (now >= nextRequestAllowedMs) {
                    nextRequestAllowedMs = now + MIN_REQUEST_INTERVAL_MS;
                    return;
                }
                waitMs = nextRequestAllowedMs - now;
            }
            try {
                Thread.sleep(waitMs);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                return;
            }
        }
    }

    static boolean looksLikeCoordinates(String text) {
        return text != null && COORDINATE_PATTERN.matcher(text.trim()).matches();
    }

    private static String resolveWithGeocoder(Context context, double latitude, double longitude) {
        try {
            if (!Geocoder.isPresent()) {
                return null;
            }
            Geocoder geocoder = new Geocoder(context, Locale.CHINA);
            List<Address> results = geocoder.getFromLocation(latitude, longitude, 1);
            if (results == null || results.isEmpty()) {
                return null;
            }
            return formatGeocoderAddress(results.get(0));
        } catch (Exception ignored) {
            return null;
        }
    }

    private static String formatGeocoderAddress(Address address) {
        if (address == null) {
            return null;
        }
        String line = cleanAddress(address.getAddressLine(0));
        if (line != null) {
            return line;
        }
        List<String> parts = new ArrayList<>();
        addPart(parts, address.getCountryName());
        addPart(parts, address.getAdminArea());
        addPart(parts, address.getSubAdminArea());
        addPart(parts, address.getLocality());
        addPart(parts, address.getSubLocality());
        addPart(parts, address.getThoroughfare());
        addPart(parts, address.getSubThoroughfare());
        addPart(parts, address.getFeatureName());
        return cleanAddress(joinParts(parts));
    }

    private static String resolveWithNominatim(double latitude, double longitude) {
        try {
            String url = String.format(Locale.US,
                    "https://nominatim.openstreetmap.org/reverse?format=jsonv2"
                            + "&lat=%.6f&lon=%.6f&zoom=18&addressdetails=1&accept-language=zh-CN",
                    latitude, longitude);
            JSONObject json = new JSONObject(httpGet(url, HTTP_TIMEOUT_MS));
            JSONObject address = json.optJSONObject("address");
            if (address != null) {
                List<String> parts = new ArrayList<>();
                addJsonPart(parts, address, "state");
                addJsonPart(parts, address, "city");
                addJsonPart(parts, address, "district");
                addJsonPart(parts, address, "county");
                addJsonPart(parts, address, "suburb");
                addJsonPart(parts, address, "town");
                addJsonPart(parts, address, "road");
                addJsonPart(parts, address, "house_number");
                addJsonPart(parts, address, "neighbourhood");
                addJsonPart(parts, address, "amenity");
                String composed = cleanAddress(joinParts(parts));
                if (composed != null) {
                    return composed;
                }
            }
            String display = jsonString(json, "display_name");
            if (display != null) {
                display = display.replace(", ", " ").replace("，", " ");
                return cleanAddress(display);
            }
        } catch (Exception ignored) {
        }
        return null;
    }

    private static String resolveWithBigDataCloud(double latitude, double longitude) {
        try {
            String url = String.format(Locale.US,
                    "https://api.bigdatacloud.net/data/reverse-geocode-client"
                            + "?latitude=%.6f&longitude=%.6f&localityLanguage=zh",
                    latitude, longitude);
            JSONObject json = new JSONObject(httpGet(url, HTTP_TIMEOUT_MS));
            List<String> parts = new ArrayList<>();
            addPart(parts, jsonString(json, "principalSubdivision"));
            addPart(parts, jsonString(json, "city"));
            addPart(parts, jsonString(json, "locality"));
            String composed = cleanAddress(joinParts(parts));
            if (composed != null) {
                return composed;
            }
            JSONObject info = json.optJSONObject("localityInfo");
            JSONArray administrative = info == null ? null : info.optJSONArray("administrative");
            if (administrative != null) {
                List<String> names = new ArrayList<>();
                for (int i = 0; i < administrative.length(); ++i) {
                    JSONObject item = administrative.optJSONObject(i);
                    if (item != null) {
                        addPart(names, jsonString(item, "name"));
                    }
                }
                if (names.size() > 4) {
                    names = names.subList(names.size() - 4, names.size());
                }
                return cleanAddress(joinParts(names));
            }
        } catch (Exception ignored) {
        }
        return null;
    }

    private static String httpGet(String urlText, int timeoutMs) throws IOException {
        HttpURLConnection connection = null;
        InputStream input = null;
        try {
            URL url = new URL(urlText);
            connection = (HttpURLConnection) url.openConnection();
            connection.setConnectTimeout(timeoutMs);
            connection.setReadTimeout(timeoutMs);
            connection.setRequestMethod("GET");
            connection.setUseCaches(false);
            connection.setRequestProperty("Accept", "application/json");
            connection.setRequestProperty("Accept-Language", "zh-CN,zh;q=0.9");
            connection.setRequestProperty("User-Agent",
                    "LocationSDK-Attendance-Demo/1.0 (github.com/wiseism/location-sdk)");
            int code = connection.getResponseCode();
            if (code < 200 || code >= 300) {
                throw new IOException("HTTP " + code);
            }
            input = connection.getInputStream();
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[2048];
            int read;
            while ((read = input.read(buffer)) != -1) {
                out.write(buffer, 0, read);
                if (out.size() > 32768) {
                    throw new IOException("response too large");
                }
            }
            return new String(out.toByteArray(), StandardCharsets.UTF_8);
        } finally {
            if (input != null) {
                try {
                    input.close();
                } catch (IOException ignored) {
                }
            }
            if (connection != null) {
                connection.disconnect();
            }
        }
    }

    private static String jsonString(JSONObject object, String key) {
        if (object == null || !object.has(key) || object.isNull(key)) {
            return null;
        }
        String value = object.optString(key, "").trim();
        return value.isEmpty() || "null".equalsIgnoreCase(value) ? null : value;
    }

    private static void addJsonPart(List<String> parts, JSONObject object, String key) {
        addPart(parts, jsonString(object, key));
    }

    private static void addPart(List<String> parts, String value) {
        if (value == null) {
            return;
        }
        String clean = cleanAddress(value);
        if (clean == null) {
            return;
        }
        for (String existing : parts) {
            if (existing.equals(clean) || existing.contains(clean)) {
                return;
            }
        }
        parts.add(clean);
    }

    private static String joinParts(List<String> parts) {
        if (parts.isEmpty()) {
            return null;
        }
        boolean containsCjk = false;
        for (String part : parts) {
            if (containsCjk(part)) {
                containsCjk = true;
                break;
            }
        }
        StringBuilder out = new StringBuilder();
        for (String part : parts) {
            if (out.length() > 0) {
                out.append(containsCjk ? "" : " ");
            }
            out.append(part);
        }
        return out.toString();
    }

    private static boolean containsCjk(String text) {
        for (int i = 0; i < text.length(); ++i) {
            char c = text.charAt(i);
            if (c >= '\u4e00' && c <= '\u9fff') {
                return true;
            }
        }
        return false;
    }

    private static String cleanAddress(String raw) {
        if (raw == null) {
            return null;
        }
        StringBuilder out = new StringBuilder();
        boolean lastWasSpace = true;
        for (int i = 0; i < raw.length() && out.length() < MAX_ADDRESS_CHARS; ++i) {
            char c = raw.charAt(i);
            if (Character.isWhitespace(c) || c == '\t' || c == '\r' || c == '\n') {
                if (!lastWasSpace && out.length() > 0) {
                    out.append(' ');
                    lastWasSpace = true;
                }
            } else {
                out.append(c);
                lastWasSpace = false;
            }
        }
        String clean = out.toString().trim();
        if (clean.isEmpty() || looksLikeCoordinates(clean)) {
            return null;
        }
        return clean;
    }
}