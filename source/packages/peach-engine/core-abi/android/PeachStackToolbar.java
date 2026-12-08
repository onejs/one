package dev.peach.core;

import android.content.Context;
import android.util.TypedValue;
import android.view.MenuItem;
import android.widget.SearchView;
import android.widget.Toolbar;
import java.util.function.BiConsumer;
import org.json.JSONObject;

final class PeachStackToolbar extends Toolbar {
  private static final int SEARCH = 1;
  private static final int ACTIONS = 2;
  private final BiConsumer<String, String> events;
  private final int backIcon;
  private SearchView search;
  private Action[] currentActions = new Action[0];

  static final class Props {
    final String title, backLabel, placeholder;
    final double topInset;
    final boolean back;
    final Action[] actions;

    Props(byte[] bytes) {
      PeachContainerRecord record = new PeachContainerRecord(bytes);
      title = record.string("");
      topInset = record.number();
      back = record.flag();
      backLabel = record.string("");
      placeholder = record.string();
      actions = new Action[record.count()];
      for (int index = 0; index < actions.length; index++) actions[index] = new Action(record);
    }
  }

  private static final class Action {
    final String label, accessibilityLabel;
    final boolean disabled;

    Action(PeachContainerRecord record) {
      label = record.string("");
      disabled = record.flag();
      accessibilityLabel = record.string(label);
    }

    boolean same(Action other) {
      return disabled == other.disabled && label.equals(other.label)
          && accessibilityLabel.equals(other.accessibilityLabel);
    }
  }

  PeachStackToolbar(Context context, BiConsumer<String, String> events) {
    super(context);
    this.events = events;
    TypedValue icon = new TypedValue();
    context.getTheme().resolveAttribute(android.R.attr.homeAsUpIndicator, icon, true);
    backIcon = icon.resourceId;
    setNavigationOnClickListener(view -> events.accept("back", "{}"));
  }

  void configure(Props props) {
    setTitle(props.title);
    setNavigationIcon(props.back && backIcon != 0
        ? getContext().getDrawable(backIcon) : null);
    setNavigationContentDescription(props.backLabel);
    int inset = Math.round((float) props.topInset
        * getResources().getDisplayMetrics().density);
    setPadding(0, inset, 0, 0);
    configureActions(props.actions);
    String placeholder = props.placeholder;
    if (placeholder == null) {
      if (search != null) {
        getMenu().removeItem(SEARCH);
        search = null;
      }
      return;
    }
    if (search == null) {
      SearchView field = new SearchView(getContext());
      search = field;
      field.setOnQueryTextListener(new SearchView.OnQueryTextListener() {
        @Override public boolean onQueryTextChange(String text) {
          emit("onChangeText", text);
          return true;
        }

        @Override public boolean onQueryTextSubmit(String text) {
          emit("onSearchButtonPress", text);
          field.clearFocus();
          return true;
        }
      });
      field.setOnQueryTextFocusChangeListener((view, focused) ->
          emit(focused ? "onFocus" : "onBlur", field.getQuery().toString()));
      MenuItem item = getMenu().add(0, SEARCH, 0, placeholder);
      item.setIcon(android.R.drawable.ic_menu_search);
      item.setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS | MenuItem.SHOW_AS_ACTION_COLLAPSE_ACTION_VIEW);
      item.setActionView(field);
      item.setOnActionExpandListener(new MenuItem.OnActionExpandListener() {
        @Override public boolean onMenuItemActionExpand(MenuItem item) { return true; }

        @Override public boolean onMenuItemActionCollapse(MenuItem item) {
          emit("onCancelButtonPress", field.getQuery().toString());
          return true;
        }
      });
    }
    getMenu().findItem(SEARCH).setTitle(placeholder);
    search.setQueryHint(placeholder);
  }

  private void configureActions(Action[] actions) {
    boolean same = currentActions.length == actions.length;
    for (int index = 0; same && index < actions.length; index++)
      same = currentActions[index].same(actions[index]);
    if (same) return;
    currentActions = actions;
    getMenu().removeGroup(ACTIONS);
    for (int i = 0; i < actions.length; i++) {
      Action action = actions[i];
      int index = i;
      MenuItem item = getMenu().add(ACTIONS, ACTIONS + index, index, action.label);
      item.setEnabled(!action.disabled);
      item.setContentDescription(action.accessibilityLabel);
      item.setShowAsAction(MenuItem.SHOW_AS_ACTION_IF_ROOM | MenuItem.SHOW_AS_ACTION_WITH_TEXT);
      item.setOnMenuItemClickListener(ignored -> {
        events.accept("action", "{\"index\":" + index + "}");
        return true;
      });
    }
  }

  private void emit(String event, String text) {
    events.accept(event, "{\"text\":" + JSONObject.quote(text) + "}");
  }
}
