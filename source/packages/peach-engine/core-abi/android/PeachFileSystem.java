package dev.peach.core;

import android.content.Context;
import android.content.res.AssetManager;
import android.net.Uri;
import android.os.StatFs;
import android.util.Base64;
import android.webkit.MimeTypeMap;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.RandomAccessFile;
import java.net.URI;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.StandardCharsets;
import java.nio.file.AccessDeniedException;
import java.nio.file.DirectoryStream;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.NoSuchFileException;
import java.nio.file.NotDirectoryException;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class PeachFileSystem {
  private final AssetManager assets;
  private final Context context;
  private final Path files, cache, documents, temporary;
  private final ExecutorService queue = Executors.newSingleThreadExecutor();
  private final Map<Integer, Descriptor> handles = new HashMap<>();
  private int nextHandle = 1;

  PeachFileSystem(Context context) {
    this.context = context;
    assets = context.getAssets();
    files = context.getFilesDir().toPath();
    cache = context.getCacheDir().toPath();
    documents = files.resolve("Documents");
    temporary = cache.resolve("tmp");
  }

  synchronized String sync(String method, String raw) {
    JSONObject result = new JSONObject();
    try {
      JSONObject input = new JSONObject(raw);
      Object value = run(method, input);
      result.put("value", value == null ? JSONObject.NULL : value);
    } catch (Exception failure) {
      try {
        result.put("error", errorCode(failure) + ": FileSystem." + method + ": " + failure.getMessage());
      } catch (JSONException invalid) {
        throw new IllegalStateException(invalid);
      }
    }
    return result.toString();
  }

  void call(String method, JSONObject input, BiConsumer<String, String> reply) {
    queue.execute(() -> reply.accept(sync(method, input.toString()), null));
  }

  private Object run(String method, JSONObject input) throws Exception {
    switch (method) {
      case "getDirectories":
        Files.createDirectories(documents);
        Files.createDirectories(temporary);
        return new JSONObject()
            .put("documents", directoryUri(documents)).put("cache", directoryUri(cache))
            .put("applicationSupport", directoryUri(files)).put("temporary", directoryUri(temporary));
      case "getDiskSpace": {
        StatFs disk = new StatFs(cache.toString());
        return new JSONObject().put("available", disk.getAvailableBytes()).put("total", disk.getTotalBytes());
      }
      case "closeFile":
        closeFile(input.getInt("id"));
        return null;
      case "readHandle":
        return base64(handle(input.getInt("id")).read(input.getInt("length")));
      case "writeHandle":
        handle(input.getInt("id")).write(decode(input.getString("data"), true));
        return null;
      case "getHandleSize":
        return handle(input.getInt("id")).size();
      case "getHandleOffset":
        return handle(input.getInt("id")).offset();
      case "setHandleOffset":
        handle(input.getInt("id")).seek(input.getLong("offset"));
        return null;
    }

    Target item = target(input.getString("uri"));
    switch (method) {
      case "getInfo":
      case "pathInfo":
      case "fileDetails":
      case "directoryDetails":
        return info(method, item);
      case "listEntries":
        return listing(item);
      case "readText":
        try {
          return StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(read(item))).toString();
        } catch (CharacterCodingException invalid) {
          throw new Failure("E_FILE_ENCODING", "contents are not valid UTF-8");
        }
      case "readData":
        return base64(read(item));
      case "writeData":
        write(mutable(item), decode(input.getString("data"), input.optBoolean("base64")),
            input.optBoolean("append"));
        return null;
      case "fileDigest": {
        MessageDigest digest = MessageDigest.getInstance(input.getString("algorithm"));
        try (InputStream stream = open(item)) {
          byte[] buffer = new byte[16384];
          int count;
          while ((count = stream.read(buffer)) != -1) digest.update(buffer, 0, count);
        }
        StringBuilder hex = new StringBuilder();
        for (byte value : digest.digest()) hex.append(String.format(Locale.ROOT, "%02x", value & 0xff));
        return hex.toString();
      }
      case "createFile":
        createFile(mutable(item), input.optBoolean("intermediates"), input.optBoolean("overwrite"));
        return null;
      case "createDirectory":
        createDirectory(item, input);
        return null;
      case "makeDirectory":
        if (input.optBoolean("intermediates")) Files.createDirectories(mutable(item));
        else Files.createDirectory(mutable(item));
        return null;
      case "createChildFile": {
        Path child = file(item).resolve(name(input));
        createFile(child, false, false);
        return fileUri(child);
      }
      case "createChildDirectory": {
        Path child = file(item).resolve(name(input));
        Files.createDirectory(child);
        return fileUri(child);
      }
      case "delete":
        remove(mutable(item));
        return null;
      case "rename": {
        Path source = mutable(item);
        Path destination = source.resolveSibling(name(input));
        relocate(item, new Target(destination, null), false, false);
        return fileUri(destination);
      }
      case "copy":
      case "move":
        relocate(item, target(input.getString("destination")), input.optBoolean("overwrite"), method.equals("copy"));
        return null;
      case "openFile":
        return openFile(item, input.getString("mode"));
      default:
        throw new Failure("E_FILE_FAILED", "unknown file operation");
    }
  }

  private static String name(JSONObject input) throws Exception {
    String value = input.getString("name");
    if (value.isEmpty() || value.contains("/") || value.equals(".") || value.equals(".."))
      throw new Failure("E_FILE_FAILED", "invalid child name");
    return value;
  }

  private static final class Target {
    final Path path;
    final String asset;

    Target(Path path, String asset) {
      this.path = path;
      this.asset = asset;
    }

    boolean bundled() { return asset != null; }

    String uri() {
      if (!bundled()) return fileUri(path);
      StringBuilder uri = new StringBuilder("asset:///");
      if (!asset.isEmpty()) {
        String[] segments = asset.split("/");
        for (int index = 0; index < segments.length; index++) {
          if (index > 0) uri.append('/');
          uri.append(Uri.encode(segments[index]));
        }
      }
      return uri.toString();
    }

    Target child(String name) {
      return bundled()
          ? new Target(null, asset.isEmpty() ? name : asset + "/" + name)
          : new Target(path.resolve(name), null);
    }
  }

  private static Target target(String text) throws Failure {
    try {
      URI uri = new URI(text);
      String path = uri.getPath();
      if (path == null || !path.startsWith("/") || uri.getQuery() != null || uri.getFragment() != null)
        throw new IllegalArgumentException();
      String authority = uri.getAuthority();
      if ("asset".equals(uri.getScheme()) && authority == null) {
        String normalized = new URI(null, null, path, null).normalize().getPath();
        if (normalized.equals("/..") || normalized.startsWith("/../") || normalized.indexOf('\\') >= 0)
          throw new IllegalArgumentException();
        return new Target(null, normalized.replaceAll("^/+|/+$", ""));
      }
      if (!"file".equals(uri.getScheme()) || (authority != null && !"localhost".equals(authority)))
        throw new IllegalArgumentException();
      return new Target(Paths.get(path).normalize(), null);
    } catch (RuntimeException | java.net.URISyntaxException invalid) {
      throw new Failure("E_FILE_URI", "expected an absolute file or asset URI");
    }
  }

  private static String fileUri(Path path) { return Uri.fromFile(path.toFile()).toString(); }

  private static String directoryUri(Path path) { return fileUri(path) + "/"; }

  private static Path file(Target item) throws Failure {
    if (item.bundled()) throw new Failure("E_FILE_PERMISSION", "assets are read-only");
    return item.path;
  }

  private Path mutable(Target item) throws Exception {
    Path path = file(item);
    java.io.File resolved = path.toFile().getCanonicalFile();
    for (Path root : Arrays.asList(files, cache, documents, temporary,
        context.getDataDir().toPath(), context.getNoBackupFilesDir().toPath())) {
      if (root.toFile().getCanonicalFile().equals(resolved))
        throw new Failure("E_FILE_PERMISSION", "app root directories are protected");
    }
    return path;
  }

  private boolean assetDirectory(String name) throws IOException {
    return name.isEmpty() || assets.list(name).length > 0;
  }

  private InputStream open(Target item) throws IOException {
    if (!item.bundled()) return Files.newInputStream(item.path);
    if (assetDirectory(item.asset)) throw new Failure("E_FILE_FAILED", "expected a file");
    try {
      return assets.open(item.asset);
    } catch (IOException missing) {
      throw new NoSuchFileException(item.asset);
    }
  }

  private byte[] read(Target item) throws IOException {
    if (!item.bundled()) return Files.readAllBytes(item.path);
    try (InputStream stream = open(item)) {
      ByteArrayOutputStream output = new ByteArrayOutputStream();
      byte[] buffer = new byte[16384];
      int count;
      while ((count = stream.read(buffer)) != -1) output.write(buffer, 0, count);
      return output.toByteArray();
    }
  }

  private static String base64(byte[] bytes) { return Base64.encodeToString(bytes, Base64.NO_WRAP); }

  private static byte[] decode(String data, boolean base64) throws Failure {
    if (!base64) return data.getBytes(StandardCharsets.UTF_8);
    byte[] bytes;
    try {
      bytes = Base64.decode(data, Base64.NO_WRAP);
    } catch (IllegalArgumentException invalid) {
      throw new Failure("E_FILE_ENCODING", "invalid base64 contents");
    }
    if (!base64(bytes).equals(data)) throw new Failure("E_FILE_ENCODING", "invalid base64 contents");
    return bytes;
  }

  private void write(Path destination, byte[] bytes, boolean append) throws IOException {
    if (append) {
      Files.write(destination, bytes, StandardOpenOption.CREATE, StandardOpenOption.APPEND);
      return;
    }
    Path temporary = Files.createTempFile(destination.getParent(), ".one-", ".tmp");
    try {
      Files.write(temporary, bytes);
      Files.move(temporary, destination, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
    } finally {
      Files.deleteIfExists(temporary);
    }
  }

  private boolean isDirectory(Target item) throws IOException {
    return item.bundled() ? assetDirectory(item.asset) : Files.isDirectory(item.path);
  }

  private List<String> childNames(Target directory) throws IOException {
    if (directory.bundled()) {
      if (!assetDirectory(directory.asset)) throw new NotDirectoryException(directory.asset);
      return Arrays.asList(assets.list(directory.asset));
    }
    List<String> names = new ArrayList<>();
    try (DirectoryStream<Path> stream = Files.newDirectoryStream(directory.path)) {
      for (Path child : stream) names.add(child.getFileName().toString());
    }
    return names;
  }

  private JSONArray listing(Target directory) throws Exception {
    List<String> children = childNames(directory);
    children.sort(Comparator.naturalOrder());
    JSONArray result = new JSONArray();
    for (String name : children) {
      Target child = directory.child(name);
      result.put(new JSONObject().put("name", name).put("uri", child.uri())
          .put("isDirectory", isDirectory(child)));
    }
    return result;
  }

  private long directorySize(Target directory) throws IOException {
    long result = 0;
    for (String name : childNames(directory)) {
      Target child = directory.child(name);
      if (child.bundled()) {
        if (assetDirectory(child.asset)) result += directorySize(child);
        else try (InputStream stream = open(child)) { result += stream.available(); }
      } else if (Files.isDirectory(child.path, LinkOption.NOFOLLOW_LINKS)) {
        result += directorySize(child);
      } else if (Files.isRegularFile(child.path)) {
        result += Files.size(child.path);
      }
    }
    return result;
  }

  private JSONObject info(String method, Target item) throws Exception {
    boolean directory = false;
    boolean exists = true;
    Long size = null, modified = null, created = null;
    try {
      if (item.bundled()) {
        directory = assetDirectory(item.asset);
        if (!directory) try (InputStream stream = open(item)) { size = (long) stream.available(); }
      } else {
        BasicFileAttributes attributes = Files.readAttributes(item.path, BasicFileAttributes.class);
        directory = attributes.isDirectory();
        size = attributes.size();
        modified = attributes.lastModifiedTime().toMillis();
        created = attributes.creationTime().toMillis();
      }
    } catch (NoSuchFileException | NotDirectoryException missing) {
      exists = false;
    }
    JSONObject result = new JSONObject().put("exists", exists);
    switch (method) {
      case "pathInfo":
        return result.put("isDirectory", exists ? directory : null);
      case "getInfo":
        return result.put("uri", item.uri()).put("isDirectory", directory)
            .put("size", size).put("modifiedAt", modified);
      case "directoryDetails":
        if (exists && !directory) throw new Failure("E_FILE_FAILED", "expected a directory");
        return result.put("size", exists ? directorySize(item) : null)
            .put("modificationTime", modified).put("creationTime", created)
            .put("files", exists ? new JSONArray(childNames(item)) : null);
      default:
        if (directory) throw new Failure("E_FILE_FAILED", "expected a file");
        String name = item.bundled() ? item.asset : item.path.toString();
        int dot = name.lastIndexOf('.');
        String mime = !exists || dot < 0 ? null : MimeTypeMap.getSingleton()
            .getMimeTypeFromExtension(name.substring(dot + 1).toLowerCase(Locale.ROOT));
        return result.put("size", size == null ? 0 : size)
            .put("modificationTime", modified).put("creationTime", created)
            .put("mimeType", mime == null ? "" : mime);
    }
  }

  private static void createFile(Path file, boolean intermediates, boolean overwrite) throws IOException {
    if (intermediates) Files.createDirectories(file.getParent());
    if (overwrite) Files.write(file, new byte[0]);
    else Files.createFile(file);
  }

  private void createDirectory(Target item, JSONObject input) throws Exception {
    Path directory = file(item);
    if (Files.exists(directory, LinkOption.NOFOLLOW_LINKS)) {
      if (Files.isDirectory(directory) && input.optBoolean("idempotent")) return;
      if (!input.optBoolean("overwrite")) throw new FileAlreadyExistsException(directory.toString());
      remove(mutable(item));
    }
    if (input.optBoolean("intermediates")) Files.createDirectories(directory);
    else Files.createDirectory(directory);
  }

  private static void remove(Path path) throws IOException {
    if (Files.isDirectory(path, LinkOption.NOFOLLOW_LINKS)) {
      try (DirectoryStream<Path> children = Files.newDirectoryStream(path)) {
        for (Path child : children) remove(child);
      }
    }
    Files.delete(path);
  }

  private void copy(Target source, Path destination) throws IOException {
    if (!source.bundled() && Files.isSymbolicLink(source.path)) {
      Files.createSymbolicLink(destination, Files.readSymbolicLink(source.path));
    } else if (isDirectory(source)) {
      Files.createDirectory(destination);
      for (String name : childNames(source)) copy(source.child(name), destination.resolve(name));
    } else {
      try (InputStream stream = open(source)) { Files.copy(stream, destination); }
    }
  }

  private void relocate(Target source, Target target, boolean overwrite, boolean copy) throws Exception {
    Path destination = mutable(target);
    Path origin = copy ? source.path : mutable(source);
    if (origin != null) {
      Path realSource = origin.toFile().getCanonicalFile().toPath();
      Path realDestination = destination.toFile().getCanonicalFile().toPath();
      if (realDestination.startsWith(realSource))
        throw new Failure("E_FILE_FAILED", "a file or directory cannot contain its copy");
    }
    boolean occupied = Files.exists(destination, LinkOption.NOFOLLOW_LINKS);
    if (occupied && !overwrite) throw new FileAlreadyExistsException(destination.toString());
    Path stage = copy ? destination.resolveSibling(".one-copy-" + UUID.randomUUID()) : origin;
    Path backup = occupied ? destination.resolveSibling(".one-backup-" + UUID.randomUUID()) : null;
    try {
      if (copy) copy(source, stage);
      if (backup != null) Files.move(destination, backup);
      try {
        Files.move(stage, destination);
      } catch (IOException failure) {
        if (backup != null) Files.move(backup, destination);
        throw failure;
      }
      if (backup != null) remove(backup);
    } finally {
      if (copy && Files.exists(stage, LinkOption.NOFOLLOW_LINKS)) remove(stage);
    }
  }

  private static final class Descriptor {
    final RandomAccessFile file;
    final byte[] asset;
    long assetOffset;

    Descriptor(RandomAccessFile file, byte[] asset) {
      this.file = file;
      this.asset = asset;
    }

    long offset() throws IOException { return file == null ? assetOffset : file.getFilePointer(); }

    long size() throws IOException { return file == null ? asset.length : file.length(); }

    void seek(long offset) throws IOException {
      if (offset < 0) throw new Failure("E_FILE_FAILED", "invalid byte offset");
      if (file != null) file.seek(offset);
      else assetOffset = offset;
    }

    byte[] read(int length) throws IOException {
      if (length < 0) throw new Failure("E_FILE_FAILED", "invalid byte range");
      int count = (int) Math.max(0, Math.min(length, size() - offset()));
      if (file != null) {
        byte[] bytes = new byte[count];
        file.readFully(bytes);
        return bytes;
      }
      int begin = (int) Math.min(assetOffset, asset.length);
      assetOffset += count;
      return Arrays.copyOfRange(asset, begin, begin + count);
    }

    void write(byte[] bytes) throws IOException {
      if (file == null) throw new Failure("E_FILE_PERMISSION", "assets are read-only");
      file.seek(Math.min(file.getFilePointer(), file.length()));
      file.write(bytes);
    }

    void close() throws IOException { if (file != null) file.close(); }
  }

  private int openFile(Target item, String mode) throws Exception {
    int id = nextHandle++;
    if (item.bundled()) {
      if (!"r".equals(mode)) throw new Failure("E_FILE_PERMISSION", "assets are read-only");
      handles.put(id, new Descriptor(null, read(item)));
      return id;
    }
    boolean readOnly = mode.equals("r");
    Path path = readOnly ? file(item) : mutable(item);
    if ((readOnly || mode.equals("rw")) && !Files.exists(path)) throw new NoSuchFileException(path.toString());
    if (Files.isDirectory(path)) throw new Failure("E_FILE_FAILED", "expected a file");
    RandomAccessFile file = new RandomAccessFile(path.toFile(), readOnly ? "r" : "rw");
    try {
      if ("wa".equals(mode)) file.seek(file.length());
      if ("wt".equals(mode)) file.setLength(0);
      handles.put(id, new Descriptor(file, null));
    } finally {
      if (!handles.containsKey(id)) file.close();
    }
    return id;
  }

  private Descriptor handle(int id) throws Failure {
    Descriptor found = handles.get(id);
    if (found == null) throw new Failure("E_FILE_FAILED", "unknown file handle");
    return found;
  }

  private void closeFile(int id) throws IOException {
    Descriptor closing = handle(id);
    handles.remove(id);
    closing.close();
  }

  void close() {
    queue.execute(() -> {
      synchronized (this) {
        for (Descriptor handle : handles.values()) {
          try { handle.close(); }
          catch (IOException closed) { }
        }
        handles.clear();
      }
    });
    queue.shutdown();
  }

  private static String errorCode(Exception failure) {
    if (failure instanceof Failure) return ((Failure) failure).code;
    if (failure instanceof NoSuchFileException || failure instanceof NotDirectoryException ||
        failure instanceof java.io.FileNotFoundException) return "E_FILE_NOT_FOUND";
    if (failure instanceof FileAlreadyExistsException) return "E_FILE_EXISTS";
    if (failure instanceof SecurityException || failure instanceof AccessDeniedException) return "E_FILE_PERMISSION";
    return "E_FILE_FAILED";
  }

  private static final class Failure extends IOException {
    final String code;
    Failure(String code, String detail) {
      super(detail);
      this.code = code;
    }
  }
}
