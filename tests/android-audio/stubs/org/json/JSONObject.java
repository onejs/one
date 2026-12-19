package org.json;

import java.util.HashMap;
import java.util.Map;

public class JSONObject {
  private final Map<String, Object> values = new HashMap<>();

  public JSONObject put(String key, boolean value) { values.put(key, value); return this; }
  public JSONObject put(String key, double value) { values.put(key, value); return this; }
  public JSONObject put(String key, Object value) { values.put(key, value); return this; }
  public boolean getBoolean(String key) { return (Boolean) values.get(key); }
  public String getString(String key) { return (String) values.get(key); }
  public boolean has(String key) { return values.containsKey(key); }
}
