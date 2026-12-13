package dev.peach.core;

import android.app.Activity;
import android.graphics.pdf.PdfRenderer;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.print.PageRange;
import android.print.PrintAttributes;
import android.print.PrintDocumentAdapter;
import android.print.PrintDocumentInfo;
import android.print.PrintJob;
import android.print.PrintManager;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.function.BiConsumer;
import org.json.JSONException;
import org.json.JSONObject;

// One.Print on PrintManager: a PDF goes to the system print dialog, and the
// result reports whether the person printed rather than cancelled.
final class PeachPrint {
  private final Activity activity;
  private boolean busy;

  PeachPrint(Activity activity) {
    this.activity = activity;
  }

  void call(String method, JSONObject options, boolean resumed, BiConsumer<String, String> reply)
      throws JSONException {
    PrintManager manager = activity.getSystemService(PrintManager.class);
    switch (method) {
      case "isAvailable":
        reply.accept(String.valueOf(manager != null), null);
        return;
      case "printPdf":
        break;
      default:
        reply.accept(null, "E_NATIVE_SOURCE: Unknown Print method " + method);
        return;
    }
    if (busy) {
      reply.accept(null, "E_PRINT_BUSY: Print.printPdf: a print sheet is already open");
      return;
    }
    if (manager == null) {
      reply.accept(null, "E_PRINT_UNAVAILABLE: Print.printPdf: printing is unavailable");
      return;
    }
    Uri uri = Uri.parse(options.getString("fileUri"));
    String host = uri.getHost();
    if (!"file".equals(uri.getScheme()) || uri.getPath() == null
        || (host != null && !host.isEmpty() && !host.equals("localhost"))
        || uri.getQuery() != null || uri.getFragment() != null) {
      reply.accept(null, "E_PRINT_URI: Print.printPdf: a local file:// URI is required");
      return;
    }
    File file = new File(uri.getPath());
    if (!file.isFile()) {
      reply.accept(null, "E_PRINT_FILE: Print.printPdf: PDF file does not exist");
      return;
    }
    int pages;
    try (ParcelFileDescriptor descriptor = ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
         PdfRenderer renderer = new PdfRenderer(descriptor)) {
      pages = renderer.getPageCount();
    } catch (IOException | SecurityException invalid) {
      pages = 0;
    }
    if (pages < 1) {
      reply.accept(null, "E_PRINT_PDF: Print.printPdf: file is not a nonempty PDF");
      return;
    }
    if (!resumed) {
      reply.accept(null, "E_PRINT_PRESENTATION: Print.printPdf: no active view controller");
      return;
    }
    String name = file.getName();
    String jobName = options.has("jobName") ? options.getString("jobName")
        : name.contains(".") ? name.substring(0, name.lastIndexOf('.')) : name;
    int count = pages;
    PrintJob[] job = new PrintJob[1];
    busy = true;
    job[0] = manager.print(jobName, new PrintDocumentAdapter() {
      @Override public void onLayout(PrintAttributes old, PrintAttributes next, CancellationSignal cancel,
                                     LayoutResultCallback callback, Bundle extras) {
        if (cancel.isCanceled()) {
          callback.onLayoutCancelled();
          return;
        }
        callback.onLayoutFinished(new PrintDocumentInfo.Builder(name)
            .setContentType(PrintDocumentInfo.CONTENT_TYPE_DOCUMENT)
            .setPageCount(count).build(), !next.equals(old));
      }

      @Override public void onWrite(PageRange[] range, ParcelFileDescriptor destination,
                                    CancellationSignal cancel, WriteResultCallback callback) {
        try (InputStream input = new FileInputStream(file);
             OutputStream output = new FileOutputStream(destination.getFileDescriptor())) {
          byte[] chunk = new byte[16384];
          for (int read; (read = input.read(chunk)) != -1; ) {
            if (cancel.isCanceled()) {
              callback.onWriteCancelled();
              return;
            }
            output.write(chunk, 0, read);
          }
          callback.onWriteFinished(new PageRange[] {PageRange.ALL_PAGES});
        } catch (IOException failure) {
          callback.onWriteFailed(failure.getMessage());
        }
      }

      // the dialog closed: printed when the job reached the spooler; backing out leaves it created
      @Override public void onFinish() {
        busy = false;
        PrintJob printed = job[0];
        boolean completed = printed != null
            && (printed.isQueued() || printed.isStarted() || printed.isBlocked() || printed.isCompleted());
        reply.accept("{\"completed\":" + completed + "}", null);
      }
    }, null);
  }
}
