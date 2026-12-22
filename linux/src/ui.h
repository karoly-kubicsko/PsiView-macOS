// Small helpers that build GTK widgets: every part of the window is put together from these.
#pragma once

#include <adwaita.h>

#include <functional>
#include <string>
#include <vector>

namespace ui {

// Calls `f` for a signal; the arguments of the signal are left out.
void on(gpointer object, const char* signal, std::function<void()> f);
// For notify::property
void on_notify(gpointer object, const char* property, std::function<void()> f);

GtkWidget* box(GtkOrientation orientation, int spacing, const std::vector<GtkWidget*>& children = {});
GtkWidget* column(int spacing, const std::vector<GtkWidget*>& children = {});
GtkWidget* line(int spacing, const std::vector<GtkWidget*>& children = {});
GtkWidget* text(const std::string& s, const std::vector<const char*>& classes = {}, float x = 0);
GtkWidget* wrapped(const std::string& s, const std::vector<const char*>& classes = {});
GtkWidget* icon_button(const char* icon, const char* tooltip, std::function<void()> f);
void name(GtkWidget* w, const std::string& accessible);   // for screen readers
void clear(GtkWidget* box);

// A titled group of rows
GtkWidget* group(const std::string& title, const std::vector<GtkWidget*>& rows);
GtkWidget* row(const std::string& title, GtkWidget* control);

// Several choices side by side in a capsule, as ΨLab's switch at the top of its sidebar
class Capsule {
public:
    Capsule(const std::vector<std::string>& names, std::function<void(int)> chosen, bool small = false);
    GtkWidget* widget() const { return box_; }
    void set(int k);              // without a call of `chosen`
    int get() const { return active_; }
    void enable(int k, bool on);

private:
    GtkWidget* box_;
    std::vector<GtkWidget*> buttons_;
    int active_ = 0;
    bool quiet_ = false;
};

class Slider {
public:
    Slider(double low, double high, double value, std::function<void(double)> moved);
    GtkWidget* widget() const { return scale_; }
    void set(double v);           // without a call of `moved`
    void range(double low, double high);
    double get() const;

private:
    GtkWidget* scale_;
    bool quiet_ = false;
};

class Switch {
public:
    Switch(bool on, std::function<void(bool)> turned);
    GtkWidget* widget() const { return switch_; }
    void set(bool on);
    bool get() const;

private:
    GtkWidget* switch_;
    bool quiet_ = false;
};

class Choice {
public:
    Choice(const std::vector<std::string>& names, int active, std::function<void(int)> chosen);
    GtkWidget* widget() const { return drop_; }
    void set(int k);
    void set_names(const std::vector<std::string>& names, int active);
    int get() const;

private:
    GtkWidget* drop_;
    std::vector<std::string> names_;
    bool quiet_ = false;
};

// A list of rows that are made as they come into sight; rows are given by their number.
class List {
public:
    // `make` builds an empty row, `fill` puts the content of row k into it
    List(std::function<GtkWidget*()> make, std::function<void(GtkWidget*, int)> fill, std::function<void(int)> chosen);
    ~List();
    GtkWidget* widget() const { return view_; }
    void set_count(int n);
    void refresh() { set_count(count_); }
    void select(int k);           // -1: none; without a call of `chosen`
    void reveal(int k);   // scrolls it into sight
    int count() const { return count_; }

private:
    GtkWidget* view_;
    GListStore* store_;
    GtkSingleSelection* selection_;
    int count_ = 0, wanted_ = -1;
    guint waiting_ = 0;
    bool quiet_ = false;
};

}  // namespace ui
