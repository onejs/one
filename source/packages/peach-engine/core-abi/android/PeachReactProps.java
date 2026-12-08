package dev.peach.core;

import com.facebook.react.bridge.JavaOnlyArray;
import com.facebook.react.bridge.JavaOnlyMap;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Iterator;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONObject;

final class PeachReactProps {
  static JavaOnlyMap map(Map<String, Object> props) {
    ArrayList<Object> entries = new ArrayList<>(props.size() * 2);
    props.forEach((key, value) -> {
      entries.add(key);
      entries.add(value);
    });
    return JavaOnlyMap.of(entries.toArray());
  }

  static Object value(Object value) {
    if (value == JSONObject.NULL) return null;
    if (value instanceof Number) return ((Number) value).doubleValue();
    if (value instanceof JSONObject) {
      JSONObject object = (JSONObject) value;
      Map<String, Object> props = new HashMap<>();
      for (Iterator<String> keys = object.keys(); keys.hasNext();) {
        String key = keys.next();
        props.put(key, value(object.opt(key)));
      }
      return map(props);
    }
    if (value instanceof JSONArray) {
      JSONArray array = (JSONArray) value;
      ArrayList<Object> items = new ArrayList<>(array.length());
      for (int index = 0; index < array.length(); index++) items.add(value(array.opt(index)));
      return JavaOnlyArray.from(items);
    }
    return value;
  }
}
