package dev.peach.core;

import android.app.DatePickerDialog;
import android.app.Dialog;
import android.app.TimePickerDialog;
import android.content.Context;
import android.text.format.DateFormat;
import android.view.ContextThemeWrapper;
import android.widget.DatePicker;
import java.util.Calendar;
import java.util.Date;
import java.util.function.BiConsumer;
import java.util.function.BooleanSupplier;

final class PeachDOMDateInput extends PeachDOMPicker {
  private final BiConsumer<String, String> emit;
  private Props spec;

  static final class Props {
    final int revision, acknowledged;
    final long value;
    final double min, max;
    final String components, label;
    final boolean disabled;

    Props(PeachContainerRecord record) {
      revision = (int) record.number();
      acknowledged = (int) record.number();
      value = (long) record.number();
      min = record.number();
      max = record.number();
      components = record.string("");
      label = record.string("");
      disabled = record.flag();
    }
  }
  private Dialog picker;

  PeachDOMDateInput(Context context, BooleanSupplier canStartTouch, BiConsumer<String, String> emit) {
    super(context, canStartTouch);
    this.emit = emit;
  }

  void configure(Props next) {
    if (spec != null && spec.revision != next.revision) close();
    spec = next;
    Date value = new Date(next.value);
    String components = next.components;
    String date = DateFormat.getDateFormat(getContext()).format(value);
    String time = DateFormat.getTimeFormat(getContext()).format(value);
    setText("date".equals(components) ? date
        : "hourAndMinute".equals(components) ? time : date + " " + time);
    setContentDescription(next.label);
    setEnabled(!next.disabled);
    if (!isEnabled()) close();
  }

  @Override void open() {
    if (picker != null || !isEnabled()) return;
    Calendar selected = dayTime(spec.value);
    Context themed = new ContextThemeWrapper(getContext(), PeachActivity.materialTheme(getContext()));
    String components = spec.components;
    if ("hourAndMinute".equals(components)) showTime(themed, selected, spec);
    else showDate(themed, selected, spec, "dateAndTime".equals(components));
  }

  private void showDate(Context themed, Calendar selected, Props opened, boolean includesTime) {
    int year = selected.get(Calendar.YEAR);
    int month = selected.get(Calendar.MONTH);
    int day = selected.get(Calendar.DAY_OF_MONTH);
    DatePickerDialog date = new DatePickerDialog(themed, (view, y, m, d) -> {
      selected.set(y, m, d);
      if (includesTime) showTime(themed, selected, opened);
      else changed(selected, opened);
    }, year, month, day);
    DatePicker calendar = date.getDatePicker();
    long min = !Double.isNaN(opened.min) ? midnight((long) opened.min)
        : Math.min(calendar.getMinDate(), midnight(selected.getTimeInMillis()));
    long max = !Double.isNaN(opened.max) ? midnight((long) opened.max)
        : Math.max(calendar.getMaxDate(), midnight(selected.getTimeInMillis()));
    if (min > calendar.getMaxDate()) calendar.setMaxDate(max);
    calendar.setMinDate(min);
    calendar.setMaxDate(max);
    calendar.updateDate(year, month, day);
    show(date);
  }

  private void showTime(Context themed, Calendar selected, Props opened) {
    TimePickerDialog time = new TimePickerDialog(themed, (view, hour, minute) -> {
      selected.set(Calendar.HOUR_OF_DAY, hour);
      selected.set(Calendar.MINUTE, minute);
      changed(selected, opened);
    }, selected.get(Calendar.HOUR_OF_DAY), selected.get(Calendar.MINUTE),
        DateFormat.is24HourFormat(getContext()));
    show(time);
  }

  private void show(Dialog next) {
    picker = next;
    next.setOnDismissListener(ignored -> { if (picker == next) picker = null; });
    next.show();
  }

  private void changed(Calendar selected, Props opened) {
    int revision = opened.revision;
    if (spec.revision != revision || !isEnabled()) return;
    int count = spec.acknowledged + 1;
    emit.accept("change", "{\"value\":" + selected.getTimeInMillis() + ",\"eventCount\":" + count
        + ",\"revision\":" + revision + "}");
  }

  private static Calendar dayTime(long timestamp) {
    Calendar value = Calendar.getInstance();
    value.setTimeInMillis(timestamp);
    return value;
  }

  private static long midnight(long timestamp) {
    Calendar day = dayTime(timestamp);
    day.set(Calendar.HOUR_OF_DAY, 0);
    day.set(Calendar.MINUTE, 0);
    day.set(Calendar.SECOND, 0);
    day.set(Calendar.MILLISECOND, 0);
    return day.getTimeInMillis();
  }

  void close() {
    if (picker == null) return;
    Dialog open = picker;
    picker = null;
    open.dismiss();
  }

  @Override protected void onDetachedFromWindow() {
    close();
    super.onDetachedFromWindow();
  }
}
