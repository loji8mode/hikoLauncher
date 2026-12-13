package org.hikolauncher.cosmetic;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.net.HttpURLConnection;
import java.net.URI;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Pure cosmetic-only runtime hook for "Vanilla + hiko Cosmetic Support" (GPL-3.0-only).
 *
 * Security & Architecture Invariants:
 *  - Intercepts ONLY getPackedTextures(GameProfile) and unpackTextures(Property) on
 *    MinecraftServicesSessionService (MC 26.x+) and YggdrasilMinecraftSessionService (MC 1.20-1.21.x).
 *  - NEVER intercepts joinServer, hasJoinedServer, fetchProfile, accessToken, or any authentication/entitlement call.
 *  - Queries ONLY hikoLauncher's local loopback-only CosmeticSyncBridge (127.0.0.1) using a per-launch bridge token.
 *  - Preserves official Mojang skins, capes, and elytras cleanly whenever no hiko cosmetic skin overrides a player.
 */
public final class HikoCosmeticHook {
    private static final String BRIDGE_PORT_PROP = "hiko.cosmetic.bridgePort";
    private static final String BRIDGE_TOKEN_PROP = "hiko.cosmetic.bridgeToken";
    private static final String SENTINEL_PREFIX = "HIKO_COSMETIC_V1:";
    private static final int CONNECT_TIMEOUT_MS = 1200;
    private static final int READ_TIMEOUT_MS = 2000;

    // Preserves any original Mojang Property (e.g. official cape/elytra) alongside a sentinel value
    private static final ConcurrentHashMap<String, Object> ORIGINAL_PROPS = new ConcurrentHashMap<>();

    private HikoCosmeticHook() {}

    public static Object getPackedTextures(Object sessionService, Object gameProfile) {
        Object origProp = invokeOriginal(sessionService, "hiko$orig$getPackedTextures", gameProfile);
        if (gameProfile == null) {
            return origProp;
        }
        try {
            String[] resolved = queryBridge(gameProfile); // [sha256, model, url]
            if (resolved != null) {
                String sentinelVal = SENTINEL_PREFIX + resolved[0] + "|" + resolved[1] + "|" + resolved[2];
                if (origProp != null && ORIGINAL_PROPS.size() < 1024) {
                    ORIGINAL_PROPS.put(sentinelVal, origProp);
                }
                ClassLoader cl = sessionService.getClass().getClassLoader();
                Class<?> propCls = Class.forName("com.mojang.authlib.properties.Property", false, cl);
                Constructor<?> ctor = propCls.getConstructor(String.class, String.class);
                return ctor.newInstance("textures", sentinelVal);
            }
        } catch (Throwable ignored) {
            // Never disrupt Vanilla rendering if cosmetic lookup fails.
        }
        return origProp;
    }

    public static Object unpackTextures(Object sessionService, Object property) {
        if (property != null) {
            try {
                String val = extractPropertyValue(property);
                if (val != null && val.startsWith(SENTINEL_PREFIX)) {
                    String rest = val.substring(SENTINEL_PREFIX.length());
                    int p1 = rest.indexOf('|');
                    int p2 = (p1 > 0) ? rest.indexOf('|', p1 + 1) : -1;
                    if (p1 > 0 && p2 > p1) {
                        String model = rest.substring(p1 + 1, p2);
                        String texUrl = rest.substring(p2 + 1);
                        String portStr = System.getProperty(BRIDGE_PORT_PROP, "").trim();
                        if (texUrl.startsWith("http://127.0.0.1:" + portStr + "/cosmetic/v1/textures/")) {
                            Object origCape = null;
                            Object origElytra = null;
                            Object origProp = ORIGINAL_PROPS.get(val);
                            if (origProp != null) {
                                Object origTex = invokeOriginal(sessionService, "hiko$orig$unpackTextures", origProp);
                                if (origTex != null) {
                                    try {
                                        origCape = origTex.getClass().getMethod("cape").invoke(origTex);
                                        origElytra = origTex.getClass().getMethod("elytra").invoke(origTex);
                                    } catch (Throwable ignored) {}
                                }
                            }
                            return buildProfileTextures(sessionService.getClass().getClassLoader(),
                                                        texUrl, model, origCape, origElytra);
                        }
                    }
                }
            } catch (Throwable ignored) {
                // Fall back cleanly to original unpackTextures
            }
        }
        return invokeOriginal(sessionService, "hiko$orig$unpackTextures", property);
    }

    private static Object invokeOriginal(Object target, String methodName, Object arg) {
        try {
            Class<?> cls = target.getClass();
            while (cls != null) {
                for (Method m : cls.getDeclaredMethods()) {
                    if (m.getName().equals(methodName) && m.getParameterCount() == 1) {
                        m.setAccessible(true);
                        return m.invoke(target, arg);
                    }
                }
                cls = cls.getSuperclass();
            }
        } catch (Throwable ignored) {}
        return null;
    }

    private static String extractPropertyValue(Object property) {
        for (String mName : new String[]{"value", "getValue"}) {
            try {
                Method m = property.getClass().getMethod(mName);
                Object v = m.invoke(property);
                if (v instanceof String) return (String) v;
            } catch (Throwable ignored) {}
        }
        return null;
    }

    private static String extractProfileUuid(Object gameProfile) {
        for (String mName : new String[]{"id", "getId"}) {
            try {
                Method m = gameProfile.getClass().getMethod(mName);
                Object v = m.invoke(gameProfile);
                if (v instanceof UUID) {
                    return v.toString().replace("-", "").toLowerCase();
                }
            } catch (Throwable ignored) {}
        }
        return "";
    }

    private static String extractProfileName(Object gameProfile) {
        for (String mName : new String[]{"name", "getName"}) {
            try {
                Method m = gameProfile.getClass().getMethod(mName);
                Object v = m.invoke(gameProfile);
                if (v instanceof String && !((String) v).isEmpty()) {
                    return (String) v;
                }
            } catch (Throwable ignored) {}
        }
        return "";
    }

    private static String[] queryBridge(Object gameProfile) throws Exception {
        String portStr = System.getProperty(BRIDGE_PORT_PROP, "").trim();
        String token = System.getProperty(BRIDGE_TOKEN_PROP, "").trim();
        if (portStr.isEmpty() || token.isEmpty()) return null;
        int port;
        try {
            port = Integer.parseInt(portStr);
        } catch (NumberFormatException e) {
            return null;
        }
        if (port < 1024 || port > 65535) return null;

        String uuid = extractProfileUuid(gameProfile);
        String name = extractProfileName(gameProfile);
        if (uuid.isEmpty() && name.isEmpty()) return null;

        String query = "http://127.0.0.1:" + port + "/cosmetic/v1/resolve?uuid="
            + URLEncoder.encode(uuid, StandardCharsets.UTF_8)
            + "&name=" + URLEncoder.encode(name, StandardCharsets.UTF_8);

        HttpURLConnection conn = (HttpURLConnection) URI.create(query).toURL().openConnection();
        conn.setRequestMethod("GET");
        conn.setConnectTimeout(CONNECT_TIMEOUT_MS);
        conn.setReadTimeout(READ_TIMEOUT_MS);
        conn.setInstanceFollowRedirects(false);
        conn.setRequestProperty("X-Hiko-Bridge-Token", token);

        int status = conn.getResponseCode();
        if (status != 200) {
            conn.disconnect();
            return null;
        }

        StringBuilder sb = new StringBuilder();
        try (BufferedReader br = new BufferedReader(new InputStreamReader(conn.getInputStream(), StandardCharsets.UTF_8))) {
            String line;
            while ((line = br.readLine()) != null && sb.length() < 8192) {
                sb.append(line);
            }
        } finally {
            conn.disconnect();
        }

        String json = sb.toString();
        String sha256 = extractJsonString(json, "sha256");
        String model = extractJsonString(json, "model");
        String texUrl = extractJsonString(json, "url");
        if (sha256 == null || sha256.length() != 64 || texUrl == null ||
            !texUrl.startsWith("http://127.0.0.1:" + port + "/cosmetic/v1/textures/")) {
            return null;
        }
        return new String[]{sha256, (model != null ? model : "default"), texUrl};
    }

    private static Object buildProfileTextures(ClassLoader cl,
                                               String texUrl,
                                               String model,
                                               Object origCape,
                                               Object origElytra) throws Exception {
        Class<?> texCls = Class.forName("com.mojang.authlib.minecraft.MinecraftProfileTexture", false, cl);
        Class<?> texturesCls = Class.forName("com.mojang.authlib.minecraft.MinecraftProfileTextures", false, cl);
        Class<?> sigCls = Class.forName("com.mojang.authlib.SignatureState", false, cl);

        Map<String, String> meta = null;
        if ("slim".equalsIgnoreCase(model)) {
            Map<String, String> m = new HashMap<>();
            m.put("model", "slim");
            meta = Collections.unmodifiableMap(m);
        }
        Constructor<?> texCtor = texCls.getConstructor(String.class, Map.class);
        Object skinTex = texCtor.newInstance(texUrl, meta);
        Object signedEnum = sigCls.getField("SIGNED").get(null);
        Constructor<?> texturesCtor = texturesCls.getConstructor(texCls, texCls, texCls, sigCls);
        return texturesCtor.newInstance(skinTex, origCape, origElytra, signedEnum);
    }

    private static String extractJsonString(String json, String key) {
        String needle = "\"" + key + "\"";
        int idx = json.indexOf(needle);
        if (idx < 0) return null;
        int colon = json.indexOf(':', idx + needle.length());
        if (colon < 0) return null;
        int start = json.indexOf('"', colon + 1);
        if (start < 0) return null;
        StringBuilder out = new StringBuilder();
        boolean esc = false;
        for (int i = start + 1; i < json.length(); i++) {
            char c = json.charAt(i);
            if (esc) {
                out.append(c);
                esc = false;
            } else if (c == '\\') {
                esc = true;
            } else if (c == '"') {
                return out.toString();
            } else {
                out.append(c);
            }
        }
        return null;
    }
}
