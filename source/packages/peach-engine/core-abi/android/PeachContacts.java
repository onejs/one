package dev.peach.core;

import android.Manifest;
import android.app.Activity;
import android.content.ContentProviderOperation;
import android.content.ContentProviderResult;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.provider.ContactsContract;
import android.provider.ContactsContract.CommonDataKinds.Email;
import android.provider.ContactsContract.CommonDataKinds.Phone;
import android.provider.ContactsContract.CommonDataKinds.StructuredName;
import android.provider.ContactsContract.CommonDataKinds.StructuredPostal;
import android.provider.ContactsContract.Data;
import android.provider.ContactsContract.RawContacts;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

// One.Contacts on ContactsContract. a contact's identifier is its aggregate
// contact id; new contacts are local raw contacts, and edits change the first
// raw contact. a status is notDetermined while Android would still prompt.
final class PeachContacts {
  private static final int PERMISSION = 0x6106;
  private static final int PICK = 0x6107;
  private static final String REQUESTED = "one.contacts.requested";
  private static final String[] PERMISSIONS = {
    Manifest.permission.READ_CONTACTS, Manifest.permission.WRITE_CONTACTS
  };

  private final Activity activity;
  private final ContentResolver resolver;
  private final SharedPreferences preferences;
  private final List<BiConsumer<String, String>> permissionReplies = new ArrayList<>();
  private BiConsumer<String, String> picking;

  PeachContacts(Activity activity) {
    this.activity = activity;
    this.resolver = activity.getContentResolver();
    this.preferences = activity.getPreferences(Activity.MODE_PRIVATE);
  }

  String sync(String method, String options) {
    try {
      if (!"getPermissionStatus".equals(method))
        return new JSONObject().put("error", "E_NATIVE_SOURCE: Unknown Contacts method " + method).toString();
      return new JSONObject().put("value", status()).toString();
    } catch (JSONException failure) {
      return "{\"error\":\"E_CONTACTS_FETCH: Contacts: invalid native reply\"}";
    }
  }

  void call(String method, JSONObject options, boolean resumed, BiConsumer<String, String> reply)
      throws JSONException {
    String verb = "Contacts." + ("remove".equals(method) ? "delete" : method);
    if (!declared()) {
      reply.accept(null, "E_CONTACTS_MANIFEST: " + verb + ": set native.app.contacts.usage");
      return;
    }
    switch (method) {
      case "requestPermission":
        if (!"notDetermined".equals(status())) {
          reply.accept(JSONObject.quote(status()), null);
        } else if (!permissionReplies.isEmpty()) {
          permissionReplies.add(reply);
        } else if (!resumed) {
          reply.accept(null, "E_CONTACTS_PERMISSION: Contacts.requestPermission: app must be active");
        } else {
          permissionReplies.add(reply);
          activity.requestPermissions(PERMISSIONS, PERMISSION);
        }
        return;
      case "pickContact":
        // Android's picker grants only the picked contact row, not its phones and emails
        if (!"authorized".equals(status())) {
          reply.accept(null, "E_CONTACTS_PERMISSION: Contacts.pickContact: Contacts permission is required");
          return;
        }
        if (picking != null) {
          reply.accept(null, "E_CONTACTS_PICKER: Contacts.pickContact: a picker is already open");
          return;
        }
        picking = reply;
        activity.startActivityForResult(
            new Intent(Intent.ACTION_PICK, ContactsContract.Contacts.CONTENT_URI), PICK);
        return;
      default:
        break;
    }
    if (!"authorized".equals(status())) {
      reply.accept(null, "E_CONTACTS_PERMISSION: " + verb + ": Contacts permission is required");
      return;
    }
    new Thread(() -> {
      try {
        reply.accept(run(method, verb, options), null);
      } catch (Failure failure) {
        reply.accept(null, failure.getMessage());
      } catch (Exception failure) {
        String code = "create".equals(method) || "update".equals(method) ? "E_CONTACTS_SAVE"
            : "remove".equals(method) ? "E_CONTACTS_DELETE" : "E_CONTACTS_FETCH";
        reply.accept(null, code + ": " + verb + ": " + failure.getMessage());
      }
    }, "one.contacts").start();
  }

  boolean onPermission(int code) {
    if (code != PERMISSION) return false;
    preferences.edit().putBoolean(REQUESTED, true).apply();
    List<BiConsumer<String, String>> pending = new ArrayList<>(permissionReplies);
    permissionReplies.clear();
    for (BiConsumer<String, String> reply : pending) reply.accept(JSONObject.quote(status()), null);
    return true;
  }

  boolean onResult(int code, int result, Intent data) {
    if (code != PICK || picking == null) return false;
    BiConsumer<String, String> reply = picking;
    picking = null;
    Uri picked = result == Activity.RESULT_OK && data != null ? data.getData() : null;
    if (picked == null) {
      reply.accept("null", null);
      return true;
    }
    new Thread(() -> {
      try {
        reply.accept(contact(ContentUris.parseId(picked)).toString(), null);
      } catch (Exception failure) {
        reply.accept(null, "E_CONTACTS_PICKER: Contacts.pickContact: " + failure.getMessage());
      }
    }, "one.contacts").start();
    return true;
  }

  private static final class Failure extends Exception {
    Failure(String code, String verb, String message) {
      super(code + ": " + verb + ": " + message);
    }
  }

  private String run(String method, String verb, JSONObject options) throws Exception {
    switch (method) {
      case "search": {
        String name = options.getString("name").trim();
        double limit = options.getDouble("limit");
        if (name.isEmpty() || !(limit >= 1 && limit <= 100) || Math.rint(limit) != limit)
          throw new Failure("E_CONTACTS_INPUT", verb, "provide a name and an integer limit from 1 to 100");
        JSONArray found = new JSONArray();
        try (Cursor cursor = resolver.query(
            Uri.withAppendedPath(ContactsContract.Contacts.CONTENT_FILTER_URI, Uri.encode(name)),
            new String[] {ContactsContract.Contacts._ID}, null, null,
            ContactsContract.Contacts.SORT_KEY_PRIMARY)) {
          while (cursor != null && cursor.moveToNext() && found.length() < limit)
            found.put(contact(cursor.getLong(0)));
        }
        return found.toString();
      }
      case "create": {
        JSONObject input = options.getJSONObject("input");
        String given = input.getString("givenName").trim();
        String middle = input.optString("middleName").trim();
        String family = input.getString("familyName").trim();
        if (given.isEmpty() && family.isEmpty())
          throw new Failure("E_CONTACTS_INPUT", verb, "provide a given or family name");
        JSONArray phones = input.getJSONArray("phoneNumbers");
        JSONArray emails = input.getJSONArray("emailAddresses");
        JSONArray addresses = input.optJSONArray("postalAddresses");
        if (hasBlank(phones) || hasBlank(emails) || !validAddresses(addresses))
          throw new Failure("E_CONTACTS_INPUT", verb, "phone, email, or postal address is invalid");
        ArrayList<ContentProviderOperation> operations = new ArrayList<>();
        operations.add(ContentProviderOperation.newInsert(RawContacts.CONTENT_URI)
            .withValue(RawContacts.ACCOUNT_TYPE, null)
            .withValue(RawContacts.ACCOUNT_NAME, null)
            .build());
        operations.add(insert(-1).withValue(Data.MIMETYPE, StructuredName.CONTENT_ITEM_TYPE)
            .withValue(StructuredName.GIVEN_NAME, given)
            .withValue(StructuredName.MIDDLE_NAME, middle)
            .withValue(StructuredName.FAMILY_NAME, family).build());
        addValues(operations, -1, phones, emails, addresses, new HashMap<>());
        ContentProviderResult[] results = resolver.applyBatch(ContactsContract.AUTHORITY, operations);
        return JSONObject.quote(String.valueOf(contactOf(ContentUris.parseId(results[0].uri))));
      }
      case "update": {
        String identifier = options.getString("identifier").trim();
        JSONObject changes = options.getJSONObject("changes");
        boolean hasName = changes.has("givenName") || changes.has("middleName") || changes.has("familyName");
        JSONArray phones = changes.optJSONArray("phoneNumbers");
        JSONArray emails = changes.optJSONArray("emailAddresses");
        JSONArray addresses = changes.optJSONArray("postalAddresses");
        if (identifier.isEmpty() || !(hasName || phones != null || emails != null || addresses != null))
          throw new Failure("E_CONTACTS_INPUT", verb, "an identifier and at least one change are required");
        if (phones != null && hasBlank(phones))
          throw new Failure("E_CONTACTS_INPUT", verb, "phone numbers cannot be blank");
        if (emails != null && hasBlank(emails))
          throw new Failure("E_CONTACTS_INPUT", verb, "email addresses cannot be blank");
        if (addresses != null && !validAddresses(addresses))
          throw new Failure("E_CONTACTS_INPUT", verb, "postal address is invalid");
        long contact = parseId(identifier, verb);
        JSONObject current = contact(contact);
        long raw = rawContactOf(contact, verb);
        Map<String, ContentValues> kept = labels(raw);
        ArrayList<ContentProviderOperation> operations = new ArrayList<>();
        if (hasName) {
          String given = changes.optString("givenName", current.getString("givenName")).trim();
          String family = changes.optString("familyName", current.getString("familyName")).trim();
          if (given.isEmpty() && family.isEmpty())
            throw new Failure("E_CONTACTS_INPUT", verb, "provide a given or family name");
          String middle = changes.optString("middleName", current.getString("middleName")).trim();
          // the row also holds a prefix, a suffix and the phonetic name, so it is edited in place
          Long row = nameRow(raw);
          operations.add((row == null ? insert(raw).withValue(Data.MIMETYPE, StructuredName.CONTENT_ITEM_TYPE)
              : ContentProviderOperation.newUpdate(ContentUris.withAppendedId(Data.CONTENT_URI, row)))
              .withValue(StructuredName.GIVEN_NAME, given)
              .withValue(StructuredName.MIDDLE_NAME, middle)
              .withValue(StructuredName.FAMILY_NAME, family).build());
        }
        if (phones != null) operations.add(delete(raw, Phone.CONTENT_ITEM_TYPE));
        if (emails != null) operations.add(delete(raw, Email.CONTENT_ITEM_TYPE));
        if (addresses != null) operations.add(delete(raw, StructuredPostal.CONTENT_ITEM_TYPE));
        addValues(operations, raw, phones, emails, addresses, kept);
        resolver.applyBatch(ContactsContract.AUTHORITY, operations);
        return contact(contact).toString();
      }
      case "remove": {
        String identifier = options.getString("identifier").trim();
        if (identifier.isEmpty()) throw new Failure("E_CONTACTS_INPUT", verb, "identifier is required");
        int deleted = resolver.delete(ContentUris.withAppendedId(
            ContactsContract.Contacts.CONTENT_URI, parseId(identifier, verb)), null, null);
        if (deleted == 0) throw new Failure("E_CONTACTS_NOT_FOUND", verb, "no contact with that identifier");
        return "null";
      }
      default:
        throw new Failure("E_NATIVE_SOURCE", verb, "unknown method");
    }
  }

  // a value equal to an existing one keeps that one's type and label, as on iOS
  private void addValues(ArrayList<ContentProviderOperation> operations, long raw, JSONArray phones,
                         JSONArray emails, JSONArray addresses, Map<String, ContentValues> kept)
      throws JSONException {
    for (int index = 0; phones != null && index < phones.length(); index++) {
      String number = phones.getString(index);
      operations.add(labeled(insert(raw).withValue(Data.MIMETYPE, Phone.CONTENT_ITEM_TYPE)
          .withValue(Phone.NUMBER, number), kept.remove(Phone.CONTENT_ITEM_TYPE + number),
          Phone.TYPE_MAIN).build());
    }
    for (int index = 0; emails != null && index < emails.length(); index++) {
      String email = emails.getString(index);
      operations.add(labeled(insert(raw).withValue(Data.MIMETYPE, Email.CONTENT_ITEM_TYPE)
          .withValue(Email.ADDRESS, email), kept.remove(Email.CONTENT_ITEM_TYPE + email),
          Email.TYPE_HOME).build());
    }
    for (int index = 0; addresses != null && index < addresses.length(); index++) {
      JSONObject address = addresses.getJSONObject(index);
      ContentProviderOperation.Builder row = insert(raw)
          .withValue(Data.MIMETYPE, StructuredPostal.CONTENT_ITEM_TYPE)
          .withValue(StructuredPostal.STREET, address.optString("street"))
          .withValue(StructuredPostal.NEIGHBORHOOD, address.optString("subLocality"))
          .withValue(StructuredPostal.CITY, address.optString("city"))
          .withValue(StructuredPostal.REGION, address.optString("state"))
          .withValue(StructuredPostal.POSTCODE, address.optString("postalCode"))
          .withValue(StructuredPostal.COUNTRY, address.optString("country"));
      String label = address.optString("label", "");
      if (label.isEmpty()) row.withValue(StructuredPostal.TYPE, StructuredPostal.TYPE_HOME);
      else row.withValue(StructuredPostal.TYPE, StructuredPostal.TYPE_CUSTOM)
          .withValue(StructuredPostal.LABEL, label);
      operations.add(row.build());
    }
  }

  private static ContentProviderOperation.Builder labeled(ContentProviderOperation.Builder row,
                                                          ContentValues kept, int type) {
    if (kept == null) return row.withValue(Data.DATA2, type);
    return row.withValue(Data.DATA2, kept.getAsInteger(Data.DATA2)).withValue(Data.DATA3, kept.getAsString(Data.DATA3));
  }

  // the type (DATA2) and label (DATA3) of each phone and email, keyed by kind and value
  private Map<String, ContentValues> labels(long raw) {
    Map<String, ContentValues> kept = new HashMap<>();
    try (Cursor cursor = resolver.query(Data.CONTENT_URI,
        new String[] {Data.MIMETYPE, Data.DATA1, Data.DATA2, Data.DATA3},
        Data.RAW_CONTACT_ID + "=? AND " + Data.MIMETYPE + " IN (?,?)",
        new String[] {String.valueOf(raw), Phone.CONTENT_ITEM_TYPE, Email.CONTENT_ITEM_TYPE}, null)) {
      while (cursor != null && cursor.moveToNext()) {
        ContentValues values = new ContentValues();
        values.put(Data.DATA2, cursor.isNull(2) ? null : cursor.getInt(2));
        values.put(Data.DATA3, cursor.getString(3));
        kept.putIfAbsent(cursor.getString(0) + cursor.getString(1), values);
      }
    }
    return kept;
  }

  private static ContentProviderOperation.Builder insert(long raw) {
    ContentProviderOperation.Builder row = ContentProviderOperation.newInsert(Data.CONTENT_URI);
    return raw < 0 ? row.withValueBackReference(Data.RAW_CONTACT_ID, 0) : row.withValue(Data.RAW_CONTACT_ID, raw);
  }

  private static ContentProviderOperation delete(long raw, String mime) {
    return ContentProviderOperation.newDelete(Data.CONTENT_URI)
        .withSelection(Data.RAW_CONTACT_ID + "=? AND " + Data.MIMETYPE + "=?",
            new String[] {String.valueOf(raw), mime})
        .build();
  }

  private long contactOf(long raw) {
    try (Cursor cursor = resolver.query(ContentUris.withAppendedId(RawContacts.CONTENT_URI, raw),
        new String[] {RawContacts.CONTACT_ID}, null, null, null)) {
      return cursor != null && cursor.moveToFirst() ? cursor.getLong(0) : raw;
    }
  }

  private long rawContactOf(long contact, String verb) throws Failure {
    try (Cursor cursor = resolver.query(RawContacts.CONTENT_URI, new String[] {RawContacts._ID},
        RawContacts.CONTACT_ID + "=? AND " + RawContacts.DELETED + "=0",
        new String[] {String.valueOf(contact)}, RawContacts._ID)) {
      if (cursor == null || !cursor.moveToFirst())
        throw new Failure("E_CONTACTS_NOT_FOUND", verb, "no contact with that identifier");
      return cursor.getLong(0);
    }
  }

  private static long parseId(String identifier, String verb) throws Failure {
    try {
      return Long.parseLong(identifier);
    } catch (NumberFormatException invalid) {
      throw new Failure("E_CONTACTS_NOT_FOUND", verb, "no contact with that identifier");
    }
  }

  private Long nameRow(long raw) {
    try (Cursor cursor = resolver.query(Data.CONTENT_URI, new String[] {Data._ID},
        Data.RAW_CONTACT_ID + "=? AND " + Data.MIMETYPE + "=?",
        new String[] {String.valueOf(raw), StructuredName.CONTENT_ITEM_TYPE}, Data._ID)) {
      return cursor != null && cursor.moveToFirst() ? cursor.getLong(0) : null;
    }
  }

  private JSONObject contact(long id) throws JSONException {
    JSONObject info = new JSONObject().put("identifier", String.valueOf(id))
        .put("givenName", "").put("middleName", "").put("familyName", "").put("displayName", "");
    JSONArray phones = new JSONArray(), emails = new JSONArray(), addresses = new JSONArray();
    try (Cursor cursor = resolver.query(Data.CONTENT_URI, null, Data.CONTACT_ID + "=?",
        new String[] {String.valueOf(id)}, Data._ID)) {
      while (cursor != null && cursor.moveToNext()) {
        String mime = text(cursor, Data.MIMETYPE);
        info.put("displayName", text(cursor, Data.DISPLAY_NAME_PRIMARY));
        if (StructuredName.CONTENT_ITEM_TYPE.equals(mime)) {
          info.put("givenName", text(cursor, StructuredName.GIVEN_NAME))
              .put("middleName", text(cursor, StructuredName.MIDDLE_NAME))
              .put("familyName", text(cursor, StructuredName.FAMILY_NAME));
        } else if (Phone.CONTENT_ITEM_TYPE.equals(mime)) {
          phones.put(text(cursor, Phone.NUMBER));
        } else if (Email.CONTENT_ITEM_TYPE.equals(mime)) {
          emails.put(text(cursor, Email.ADDRESS));
        } else if (StructuredPostal.CONTENT_ITEM_TYPE.equals(mime)) {
          int type = cursor.getInt(cursor.getColumnIndexOrThrow(StructuredPostal.TYPE));
          addresses.put(new JSONObject()
              .put("label", type == StructuredPostal.TYPE_CUSTOM ? text(cursor, StructuredPostal.LABEL)
                  : StructuredPostal.getTypeLabel(activity.getResources(), type, "").toString())
              .put("street", text(cursor, StructuredPostal.STREET))
              .put("subLocality", text(cursor, StructuredPostal.NEIGHBORHOOD))
              .put("city", text(cursor, StructuredPostal.CITY))
              .put("subAdministrativeArea", "")
              .put("state", text(cursor, StructuredPostal.REGION))
              .put("postalCode", text(cursor, StructuredPostal.POSTCODE))
              .put("country", text(cursor, StructuredPostal.COUNTRY))
              .put("isoCountryCode", ""));
        }
      }
    }
    return info.put("phoneNumbers", phones).put("emailAddresses", emails).put("postalAddresses", addresses);
  }

  private static String text(Cursor cursor, String column) {
    String value = cursor.getString(cursor.getColumnIndexOrThrow(column));
    return value == null ? "" : value;
  }

  private static boolean hasBlank(JSONArray values) throws JSONException {
    for (int index = 0; index < values.length(); index++)
      if (values.getString(index).trim().isEmpty()) return true;
    return false;
  }

  private static boolean validAddresses(JSONArray values) throws JSONException {
    String[] fields = {"street", "subLocality", "city", "subAdministrativeArea", "state", "postalCode",
        "country", "isoCountryCode"};
    for (int index = 0; values != null && index < values.length(); index++) {
      JSONObject address = values.getJSONObject(index);
      if (address.has("label") && address.getString("label").trim().isEmpty()) return false;
      boolean any = false;
      for (String field : fields) any |= !address.optString(field).trim().isEmpty();
      if (!any) return false;
    }
    return true;
  }

  private String status() {
    if (granted()) return "authorized";
    return !preferences.getBoolean(REQUESTED, false)
        || activity.shouldShowRequestPermissionRationale(Manifest.permission.READ_CONTACTS)
        ? "notDetermined" : "denied";
  }

  private boolean granted() {
    for (String permission : PERMISSIONS)
      if (activity.checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) return false;
    return true;
  }

  private boolean declared() {
    try {
      String[] requested = activity.getPackageManager()
          .getPackageInfo(activity.getPackageName(), PackageManager.GET_PERMISSIONS).requestedPermissions;
      return requested != null && Arrays.asList(requested).containsAll(Arrays.asList(PERMISSIONS));
    } catch (PackageManager.NameNotFoundException failure) {
      return false;
    }
  }
}
