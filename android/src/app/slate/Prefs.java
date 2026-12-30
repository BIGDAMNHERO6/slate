package app.slate;

import android.content.Context;
import android.content.SharedPreferences;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.LinkedHashMap;
import java.util.Map;
import java.util.UUID;

/** All persisted settings. */
final class Prefs {
    static final class Slot {
        boolean enabled;
        String icon = "";   // icon id from the grid, "" = empty slot
        String name = "";   // optional screen-reader name
        int mods;           // 1 Ctrl, 2 Shift, 4 Alt
        int vk;             // Windows virtual-key code, 0 = none
        String keyLabel = "";

        boolean isEmpty() { return vk == 0 || icon.length() == 0; }

        JSONObject toJson() throws Exception {
            JSONObject o = new JSONObject();
            o.put("e", enabled); o.put("i", icon); o.put("n", name); o.put("m", mods); o.put("v", vk); o.put("k", keyLabel);
            return o;
        }

        static Slot fromJson(JSONObject o) {
            Slot s = new Slot();
            s.enabled = o.optBoolean("e"); s.icon = o.optString("i"); s.name = o.optString("n");
            s.mods = o.optInt("m"); s.vk = o.optInt("v"); s.keyLabel = o.optString("k");
            return s;
        }
    }

    private final SharedPreferences sp;

    String mode;          // auto | pen | touch
    String penButton;     // right | eraser | off
    boolean gestures, rings;
    boolean updateCheck;  // check itch.io and GitHub for a new version when the app opens
    int brightness;       // 5..100
    String edge;          // top | left | right
    String language;      // "" = system, else locale tag
    String appearance;    // system | light | dark
    final Slot[] slots = new Slot[5];
    final LinkedHashMap<String, String> paired = new LinkedHashMap<>(); // pc name -> token
    String deviceId;
    String lastPc;        // name of last Wi-Fi PC
    boolean toastTouchShown, toastPenShown, bgPromptShown;
    int idleMinutes;      // 0 = never
    boolean rotate180;
    final LinkedHashMap<String, String> ipNames = new LinkedHashMap<>(); // last known ip -> pc name

    Prefs(Context c) {
        sp = c.getSharedPreferences("settings", Context.MODE_PRIVATE);
        load();
    }

    private void load() {
        mode = sp.getString("mode", "auto");
        penButton = sp.getString("penButton", "right");
        gestures = sp.getBoolean("gestures", true);
        rings = sp.getBoolean("rings", true);
        brightness = sp.getInt("brightness", 20);
        edge = sp.getString("edge", "top");
        language = sp.getString("language", "");
        appearance = sp.getString("appearance", "system");
        deviceId = sp.getString("deviceId", null);
        if (deviceId == null) {
            deviceId = UUID.randomUUID().toString();
            sp.edit().putString("deviceId", deviceId).apply();
        }
        lastPc = sp.getString("lastPc", "");
        toastTouchShown = sp.getBoolean("toastTouch", false);
        toastPenShown = sp.getBoolean("toastPen", false);
        bgPromptShown = sp.getBoolean("bgPrompt", false);
        idleMinutes = sp.getInt("idleMinutes", 10);
        rotate180 = sp.getBoolean("rotate180", false);
        updateCheck = sp.getBoolean("updateCheck", true);
        try {
            JSONObject o = new JSONObject(sp.getString("ipNames", "{}"));
            java.util.Iterator<String> it = o.keys();
            while (it.hasNext()) { String k = it.next(); ipNames.put(k, o.getString(k)); }
        } catch (Exception e) { /* none */ }
        try {
            JSONArray a = new JSONArray(sp.getString("slots", "[]"));
            for (int i = 0; i < 5; i++) slots[i] = i < a.length() ? Slot.fromJson(a.getJSONObject(i)) : null;
        } catch (Exception e) { /* defaults below */ }
        if (slots[0] == null) {
            Slot u = new Slot(); u.enabled = true; u.icon = "undo"; u.mods = 1; u.vk = 'Z'; u.keyLabel = "Z";
            slots[0] = u;
        }
        if (slots[1] == null) {
            Slot r = new Slot(); r.enabled = true; r.icon = "redo"; r.mods = 3; r.vk = 'Z'; r.keyLabel = "Z";
            slots[1] = r;
        }
        for (int i = 2; i < 5; i++) if (slots[i] == null) slots[i] = new Slot();
        try {
            JSONObject o = new JSONObject(sp.getString("paired", "{}"));
            java.util.Iterator<String> it = o.keys();
            while (it.hasNext()) { String k = it.next(); paired.put(k, o.getString(k)); }
        } catch (Exception e) { /* none */ }
    }

    String nameForIp(String ip) {
        String n = ipNames.get(ip);
        return n == null ? "" : n;
    }

    void rememberIp(String ip, String name) {
        if (ip != null && ip.length() > 0 && !"127.0.0.1".equals(ip)) ipNames.put(ip, name);
    }

    void save() {
        SharedPreferences.Editor e = sp.edit();
        e.putString("mode", mode).putString("penButton", penButton).putBoolean("gestures", gestures)
                .putBoolean("rings", rings).putInt("brightness", brightness).putString("edge", edge)
                .putString("language", language).putString("appearance", appearance).putString("lastPc", lastPc)
                .putBoolean("toastTouch", toastTouchShown).putBoolean("toastPen", toastPenShown)
                .putBoolean("bgPrompt", bgPromptShown).putInt("idleMinutes", idleMinutes).putBoolean("rotate180", rotate180)
                .putBoolean("updateCheck", updateCheck);
        try {
            JSONArray a = new JSONArray();
            for (Slot s : slots) a.put(s.toJson());
            e.putString("slots", a.toString());
            JSONObject o = new JSONObject();
            for (Map.Entry<String, String> en : paired.entrySet()) o.put(en.getKey(), en.getValue());
            e.putString("paired", o.toString());
            JSONObject ip = new JSONObject();
            for (Map.Entry<String, String> en : ipNames.entrySet()) ip.put(en.getKey(), en.getValue());
            e.putString("ipNames", ip.toString());
        } catch (Exception ex) { /* ignore */ }
        e.apply();
    }
}
