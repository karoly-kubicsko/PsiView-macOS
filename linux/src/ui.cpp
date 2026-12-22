#include "ui.h"

#include <memory>

namespace ui {

namespace {

using Call = std::function<void()>;
void call(gpointer f) { (*static_cast<Call*>(f))(); }
void drop(gpointer f, GClosure*) { delete static_cast<Call*>(f); }

}  // namespace

void on(gpointer object, const char* signal, std::function<void()> f) {
    g_signal_connect_data(object, signal, G_CALLBACK(call), new Call(std::move(f)), drop, G_CONNECT_SWAPPED);
}

void on_notify(gpointer object, const char* property, std::function<void()> f) { on(object, (std::string("notify::") + property).c_str(), std::move(f)); }

GtkWidget* box(GtkOrientation orientation, int spacing, const std::vector<GtkWidget*>& children) {
    GtkWidget* b = gtk_box_new(orientation, spacing);
    for (GtkWidget* c : children)
        if (c) gtk_box_append(GTK_BOX(b), c);
    return b;
}
GtkWidget* column(int spacing, const std::vector<GtkWidget*>& children) { return box(GTK_ORIENTATION_VERTICAL, spacing, children); }
GtkWidget* line(int spacing, const std::vector<GtkWidget*>& children) { return box(GTK_ORIENTATION_HORIZONTAL, spacing, children); }

GtkWidget* text(const std::string& s, const std::vector<const char*>& classes, float x) {
    GtkWidget* l = gtk_label_new(s.c_str());
    gtk_label_set_xalign(GTK_LABEL(l), x);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
    for (const char* c : classes) gtk_widget_add_css_class(l, c);
    return l;
}

GtkWidget* wrapped(const std::string& s, const std::vector<const char*>& classes) {
    GtkWidget* l = text(s, classes);
    gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_NONE);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    gtk_widget_set_can_focus(l, FALSE);
    return l;
}

void name(GtkWidget* w, const std::string& accessible) { gtk_accessible_update_property(GTK_ACCESSIBLE(w), GTK_ACCESSIBLE_PROPERTY_LABEL, accessible.c_str(), -1); }

GtkWidget* icon_button(const char* icon, const char* tooltip, std::function<void()> f) {
    GtkWidget* b = gtk_button_new_from_icon_name(icon);
    gtk_widget_add_css_class(b, "flat");
    gtk_widget_add_css_class(b, "circular");
    gtk_widget_set_tooltip_text(b, tooltip);
    name(b, tooltip);
    if (f) on(b, "clicked", std::move(f));
    return b;
}

void clear(GtkWidget* b) {
    while (GtkWidget* c = gtk_widget_get_first_child(b)) gtk_box_remove(GTK_BOX(b), c);
}

GtkWidget* group(const std::string& title, const std::vector<GtkWidget*>& rows) {
    GtkWidget* inner = column(0);
    gtk_widget_add_css_class(inner, "group");
    for (GtkWidget* r : rows)
        if (r) gtk_box_append(GTK_BOX(inner), r);
    GtkWidget* outer = column(6);
    if (!title.empty()) gtk_box_append(GTK_BOX(outer), text(title, {"group-title"}));
    gtk_box_append(GTK_BOX(outer), inner);
    return outer;
}

GtkWidget* row(const std::string& title, GtkWidget* control) {
    GtkWidget* r = line(10);
    gtk_widget_add_css_class(r, "row-line");
    GtkWidget* l = text(title);
    gtk_widget_set_hexpand(l, TRUE);
    gtk_box_append(GTK_BOX(r), l);
    if (control) {
        gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
        gtk_box_append(GTK_BOX(r), control);
        name(control, title);
    }
    return r;
}

Capsule::Capsule(const std::vector<std::string>& names, std::function<void(int)> chosen, bool small) {
    box_ = line(2);
    gtk_widget_add_css_class(box_, "capsule");
    if (small) gtk_widget_add_css_class(box_, "small");
    auto f = std::make_shared<std::function<void(int)>>(std::move(chosen));
    for (std::size_t k = 0; k < names.size(); ++k) {
        GtkWidget* b = gtk_toggle_button_new_with_label(names[k].c_str());
        gtk_widget_set_hexpand(b, TRUE);
        gtk_widget_add_css_class(b, "flat");
        gtk_label_set_ellipsize(GTK_LABEL(gtk_button_get_child(GTK_BUTTON(b))), PANGO_ELLIPSIZE_END);
        if (k) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(b), GTK_TOGGLE_BUTTON(buttons_[0]));
        else gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), TRUE);
        buttons_.push_back(b);
        gtk_box_append(GTK_BOX(box_), b);
        on(b, "toggled", [this, b, k, f] {
            if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b))) return;
            active_ = static_cast<int>(k);
            if (!quiet_ && *f) (*f)(active_);
        });
    }
}

void Capsule::set(int k) {
    if (k < 0 || static_cast<std::size_t>(k) >= buttons_.size()) return;
    quiet_ = true;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(buttons_[static_cast<std::size_t>(k)]), TRUE);
    active_ = k;
    quiet_ = false;
}

void Capsule::enable(int k, bool on) { gtk_widget_set_sensitive(buttons_[static_cast<std::size_t>(k)], on); }

Slider::Slider(double low, double high, double value, std::function<void(double)> moved) {
    scale_ = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, low, high, (high - low) / 200);
    gtk_scale_set_draw_value(GTK_SCALE(scale_), FALSE);
    gtk_range_set_value(GTK_RANGE(scale_), value);
    gtk_widget_set_hexpand(scale_, TRUE);
    gtk_widget_set_size_request(scale_, 90, -1);
    on(scale_, "value-changed", [this, f = std::move(moved)] {
        if (!quiet_) f(gtk_range_get_value(GTK_RANGE(scale_)));
    });
}
void Slider::set(double v) {
    quiet_ = true;
    gtk_range_set_value(GTK_RANGE(scale_), v);
    quiet_ = false;
}
void Slider::range(double low, double high) {
    quiet_ = true;
    gtk_range_set_range(GTK_RANGE(scale_), low, high);
    quiet_ = false;
}
double Slider::get() const { return gtk_range_get_value(GTK_RANGE(scale_)); }

Switch::Switch(bool state, std::function<void(bool)> turned) {
    switch_ = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(switch_), state);
    on_notify(switch_, "active", [this, f = std::move(turned)] {
        if (!quiet_) f(gtk_switch_get_active(GTK_SWITCH(switch_)));
    });
}
void Switch::set(bool state) {
    quiet_ = true;
    gtk_switch_set_active(GTK_SWITCH(switch_), state);
    quiet_ = false;
}
bool Switch::get() const { return gtk_switch_get_active(GTK_SWITCH(switch_)); }

namespace {

// The names in a drop-down: on its button shortened to the room there is, in its list whole and with a mark at the chosen
// one. (GTK's own never shorten, and a long name would widen the panel.)
GtkListItemFactory* names_factory(GtkWidget* drop, bool in_list) {
    GtkListItemFactory* f = gtk_signal_list_item_factory_new();
    if (!in_list) {
        g_signal_connect(f, "setup", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* item, gpointer) {
                             GtkWidget* l = text("");
                             gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
                             gtk_list_item_set_child(item, l);
                         }),
                         nullptr);
        g_signal_connect(f, "bind", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* item, gpointer) {
                             gtk_label_set_text(GTK_LABEL(gtk_list_item_get_child(item)), gtk_string_object_get_string(GTK_STRING_OBJECT(gtk_list_item_get_item(item))));
                         }),
                         nullptr);
        return f;
    }
    g_signal_connect(f, "setup", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* item, gpointer) {
                         GtkWidget* l = text("");
                         GtkWidget* mark = gtk_image_new_from_icon_name("object-select-symbolic");
                         gtk_widget_set_hexpand(l, TRUE);
                         gtk_list_item_set_child(item, line(12, {l, mark}));
                     }),
                     nullptr);
    g_signal_connect(f, "bind", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* item, GtkDropDown* d) {
                         GtkWidget* l = gtk_widget_get_first_child(gtk_list_item_get_child(item));
                         gtk_label_set_text(GTK_LABEL(l), gtk_string_object_get_string(GTK_STRING_OBJECT(gtk_list_item_get_item(item))));
                         const auto mark = +[](GtkDropDown* drop, GParamSpec*, GtkListItem* i) {
                             GtkWidget* image = gtk_widget_get_last_child(gtk_list_item_get_child(i));
                             gtk_widget_set_opacity(image, gtk_drop_down_get_selected(drop) == gtk_list_item_get_position(i) ? 1 : 0);
                         };
                         mark(d, nullptr, item);
                         g_signal_connect_object(d, "notify::selected", G_CALLBACK(mark), item, G_CONNECT_DEFAULT);
                     }),
                     drop);
    g_signal_connect(f, "unbind", G_CALLBACK(+[](GtkListItemFactory*, GtkListItem* item, GtkDropDown* d) { g_signal_handlers_disconnect_matched(d, G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, item); }), drop);
    return f;
}

}  // namespace

Choice::Choice(const std::vector<std::string>& names, int active, std::function<void(int)> chosen) {
    drop_ = gtk_drop_down_new(nullptr, nullptr);
    GtkListItemFactory *button = names_factory(drop_, false), *list = names_factory(drop_, true);
    gtk_drop_down_set_factory(GTK_DROP_DOWN(drop_), button);
    gtk_drop_down_set_list_factory(GTK_DROP_DOWN(drop_), list);
    g_object_unref(button);
    g_object_unref(list);
    set_names(names, active);
    gtk_widget_add_css_class(drop_, "choice");
    on_notify(drop_, "selected", [this, f = std::move(chosen)] {
        if (!quiet_ && gtk_drop_down_get_selected(GTK_DROP_DOWN(drop_)) != GTK_INVALID_LIST_POSITION) f(get());
    });
}
void Choice::set(int k) {
    quiet_ = true;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(drop_), static_cast<guint>(k));
    quiet_ = false;
}
void Choice::set_names(const std::vector<std::string>& names, int active) {
    if (names == names_) {   // an open list stays as it is
        if (get() != active) set(active);
        return;
    }
    names_ = names;
    quiet_ = true;
    GtkStringList* l = gtk_string_list_new(nullptr);
    for (const std::string& n : names) gtk_string_list_append(l, n.c_str());
    gtk_drop_down_set_model(GTK_DROP_DOWN(drop_), G_LIST_MODEL(l));
    g_object_unref(l);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(drop_), static_cast<guint>(active));
    quiet_ = false;
}
int Choice::get() const { return static_cast<int>(gtk_drop_down_get_selected(GTK_DROP_DOWN(drop_))); }

namespace {

struct Rows {
    std::function<GtkWidget*()> make;
    std::function<void(GtkWidget*, int)> fill;
};

}  // namespace

List::List(std::function<GtkWidget*()> make, std::function<void(GtkWidget*, int)> fill, std::function<void(int)> chosen) {
    store_ = g_list_store_new(GTK_TYPE_STRING_OBJECT);
    selection_ = gtk_single_selection_new(G_LIST_MODEL(g_object_ref(store_)));
    gtk_single_selection_set_autoselect(selection_, FALSE);
    gtk_single_selection_set_can_unselect(selection_, TRUE);
    gtk_single_selection_set_selected(selection_, GTK_INVALID_LIST_POSITION);
    GtkListItemFactory* factory = gtk_signal_list_item_factory_new();
    auto* rows = new Rows{std::move(make), std::move(fill)};
    g_object_set_data_full(G_OBJECT(factory), "rows", rows, [](gpointer p) { delete static_cast<Rows*>(p); });
    g_signal_connect(factory, "setup", G_CALLBACK(+[](GtkSignalListItemFactory*, GtkListItem* item, Rows* r) { gtk_list_item_set_child(item, r->make()); }), rows);
    g_signal_connect(factory, "bind", G_CALLBACK(+[](GtkSignalListItemFactory*, GtkListItem* item, Rows* r) {
                         r->fill(gtk_list_item_get_child(item), static_cast<int>(gtk_list_item_get_position(item)));
                     }),
                     rows);
    view_ = gtk_list_view_new(GTK_SELECTION_MODEL(g_object_ref(selection_)), factory);
    g_object_ref_sink(view_);   // it outlives the window for a moment
    gtk_widget_add_css_class(view_, "rows");
    on_notify(selection_, "selected", [this, f = std::move(chosen)] {
        const guint k = gtk_single_selection_get_selected(selection_);
        if (!quiet_ && k != GTK_INVALID_LIST_POSITION) f(static_cast<int>(k));
    });
}

List::~List() {
    if (waiting_ && GTK_IS_WIDGET(view_)) gtk_widget_remove_tick_callback(view_, waiting_);
    g_object_unref(view_);
    g_object_unref(store_);
    g_object_unref(selection_);
}

void List::set_count(int n) {
    quiet_ = true;
    count_ = n;
    std::vector<gpointer> items;
    for (int k = 0; k < n; ++k) items.push_back(gtk_string_object_new(""));
    g_list_store_splice(store_, 0, g_list_model_get_n_items(G_LIST_MODEL(store_)), items.data(), static_cast<guint>(n));
    for (gpointer p : items) g_object_unref(p);
    gtk_single_selection_set_selected(selection_, GTK_INVALID_LIST_POSITION);
    quiet_ = false;
}

void List::select(int k) {
    quiet_ = true;
    gtk_single_selection_set_selected(selection_, k < 0 ? GTK_INVALID_LIST_POSITION : static_cast<guint>(k));
    quiet_ = false;
    if (k >= 0) reveal(k);
}

void List::reveal(int k) {
    wanted_ = k;
    if (k < 0 || k >= count_ || waiting_) return;
    // once the list has its place: one that has just been filled or was hidden has none yet
    waiting_ = gtk_widget_add_tick_callback(
        view_,
        [](GtkWidget* view, GdkFrameClock*, gpointer p) -> gboolean {
            auto* self = static_cast<List*>(p);
            if (gtk_widget_get_height(view) < 2) return G_SOURCE_CONTINUE;
            self->waiting_ = 0;
            if (self->wanted_ >= 0 && self->wanted_ < self->count_) gtk_list_view_scroll_to(GTK_LIST_VIEW(view), static_cast<guint>(self->wanted_), GTK_LIST_SCROLL_NONE, nullptr);
            return G_SOURCE_REMOVE;
        },
        this, nullptr);
}

}  // namespace ui
