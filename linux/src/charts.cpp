#include "charts.h"

#include <adwaita.h>

#include <algorithm>
#include <cmath>

#include "psiview/text.h"

using namespace psiview;

Chart::Chart(int height) {
    area_ = gtk_drawing_area_new();
    gtk_widget_set_size_request(area_, -1, height);
    gtk_drawing_area_set_draw_func(
        GTK_DRAWING_AREA(area_), [](GtkDrawingArea*, cairo_t* cr, int w, int h, gpointer self) { static_cast<Chart*>(self)->draw(cr, w, h); }, this, nullptr);
    GtkGesture* g = gtk_gesture_click_new();
    g_signal_connect(g, "released", G_CALLBACK(+[](GtkGestureClick*, int, double x, double y, Chart* self) {
                         self->click(x, y, gtk_widget_get_width(self->area_), gtk_widget_get_height(self->area_));
                     }),
                     this);
    gtk_widget_add_controller(area_, GTK_EVENT_CONTROLLER(g));
}

void Chart::ink(cairo_t* cr, double alpha) const {
    GdkRGBA c;
    gtk_widget_get_color(area_, &c);
    cairo_set_source_rgba(cr, static_cast<double>(c.red), static_cast<double>(c.green), static_cast<double>(c.blue), alpha);
}

void Chart::accent(cairo_t* cr, double alpha) const {
    const bool dark = adw_style_manager_get_dark(adw_style_manager_get_default());
    cairo_set_source_rgba(cr, dark ? 0.47 : 0.11, dark ? 0.68 : 0.44, dark ? 0.98 : 0.85, alpha);
}

void Chart::write(cairo_t* cr, const std::string& s, double x, double y, double size, double align, bool bold) const {
    PangoLayout* l = pango_cairo_create_layout(cr);
    PangoFontDescription* f = pango_font_description_copy(pango_context_get_font_description(gtk_widget_get_pango_context(area_)));
    pango_font_description_set_absolute_size(f, size * PANGO_SCALE);
    if (bold) pango_font_description_set_weight(f, PANGO_WEIGHT_SEMIBOLD);
    pango_layout_set_font_description(l, f);
    pango_font_description_free(f);
    pango_layout_set_text(l, s.c_str(), -1);
    int w, h;
    pango_layout_get_pixel_size(l, &w, &h);
    cairo_move_to(cr, x - align * w, y - 0.5 * h);
    pango_cairo_show_layout(cr, l);
    g_object_unref(l);
}

// ------------------------------------------------------------------------------------- orbital energies

LevelDiagram::LevelDiagram(std::function<void(int)> chosen) : Chart(214), chosen_(std::move(chosen)) {
    gtk_accessible_update_property(GTK_ACCESSIBLE(area_), GTK_ACCESSIBLE_PROPERTY_LABEL, "Orbital energy levels", -1);
}

void LevelDiagram::set(std::shared_ptr<const Document> d, int set, int selected) {
    doc_ = std::move(d);
    set_ = set;
    selected_ = selected;
    shown_.clear();
    below_ = above_ = 0;
    if (!doc_ || static_cast<std::size_t>(set_) >= doc_->orbitals.sets.size()) return;
    const OrbitalSet& s = doc_->orbitals.sets[static_cast<std::size_t>(set_)];
    double homo = kNone, lumo = kNone, lowest = 1e300, highest = -1e300;
    for (const Orbital& o : s.orbitals) {
        if (!has(o.energy)) continue;
        lowest = std::min(lowest, o.energy);
        highest = std::max(highest, o.energy);
        if (o.occupation > 0) homo = has(homo) ? std::max(homo, o.energy) : o.energy;
        else if (!has(lumo) || o.energy < lumo) lumo = o.energy;
    }
    if (lowest > highest) return;
    if (!s.hydrogenic.empty()) {
        low_ = lowest - 0.05 * (highest - lowest + 0.1);
        high_ = highest + 0.05 * (highest - lowest + 0.1);
    } else {
        if (!has(homo)) homo = lowest;
        if (!has(lumo)) lumo = homo + 0.5;
        low_ = std::max(lowest, homo - 1.2) - 0.05;
        high_ = std::min(highest, lumo + 0.8) + 0.05;
    }
    for (std::size_t k = 0; k < s.orbitals.size(); ++k) {
        const double e = s.orbitals[k].energy;
        if (!has(e)) continue;
        if (e < low_) ++below_;
        else if (e > high_) ++above_;
        else if (!shown_.empty() && std::fabs(shown_.back().energy - e) < 1e-4) shown_.back().orbitals.push_back(static_cast<int>(k));
        else shown_.push_back({e, {static_cast<int>(k)}});
    }
    redraw();
}

void LevelDiagram::select(int k) {
    selected_ = k;
    redraw();
}

double LevelDiagram::place(double e, double h) const { return h - 14 - (e - low_) / std::max(high_ - low_, 1e-9) * (h - 30); }

void LevelDiagram::draw(cairo_t* cr, double w, double h) {
    if (!doc_ || shown_.empty()) return;
    const OrbitalSet& s = doc_->orbitals.sets[static_cast<std::size_t>(set_)];
    const double x0 = 46;
    ink(cr, 0.35);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, x0 + 0.5, 8);
    cairo_line_to(cr, x0 + 0.5, h - 8);
    cairo_stroke(cr);
    // ticks in eV
    const double range = (high_ - low_) * kHartreeInEV;
    double step = 1;
    for (const double t : {0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 500.0, 1000.0, 5000.0})
        if (range / t <= 7) {
            step = t;
            break;
        }
    for (double t = std::ceil(low_ * kHartreeInEV / step) * step; t <= high_ * kHartreeInEV + 1e-9; t += step) {
        const double y = place(t / kHartreeInEV, h);
        ink(cr, 0.35);
        cairo_move_to(cr, x0 - 4, std::floor(y) + 0.5);
        cairo_line_to(cr, x0, std::floor(y) + 0.5);
        cairo_stroke(cr);
        ink(cr, 0.6);
        write(cr, pretty(t, step < 1 ? 1 : 0), x0 - 7, y, 10.5, 1);
    }
    double last_label = 1e9;
    for (std::size_t at = 0; at < shown_.size(); ++at) {
        const Level& l = shown_[at];
        const bool room = at + 1 >= shown_.size() || place(l.energy, h) - place(shown_[at + 1].energy, h) > 13;   // for the electrons above it
        const double y = place(l.energy, h), n = static_cast<double>(l.orbitals.size());
        const double width = std::min(40.0, (w - x0 - 62) / n - 6);
        std::string mark;
        for (std::size_t slot = 0; slot < l.orbitals.size(); ++slot) {
            const int k = l.orbitals[slot];
            const Orbital& o = s.orbitals[static_cast<std::size_t>(k)];
            const double x = x0 + 16 + static_cast<double>(slot) * (width + 6);
            if (k == selected_) accent(cr);
            else ink(cr, o.occupation > 0 ? 0.92 : 0.42);
            cairo_set_line_width(cr, k == selected_ ? 3.4 : 1.8);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            cairo_move_to(cr, x, y);
            cairo_line_to(cr, x + std::max(width, 1.5), y);
            cairo_stroke(cr);
            if (o.occupation > 0.5 && width > 11 && room && s.hydrogenic.empty()) {
                if (k == selected_) accent(cr);
                else ink(cr, 0.75);
                write(cr, o.occupation > 1.5 ? "↑↓" : (s.spin == OrbitalSet::Spin::beta ? "↓" : "↑"), x + width / 2, y - 7.5, 9.5, 0.5);
            }
            if (o.label == "HOMO" || o.label == "LUMO") mark = o.label;
        }
        if (!mark.empty()) {
            accent(cr);
            write(cr, mark, x0 + 20 + n * (width + 6), y, 10.5, 0, true);
        } else if (!s.hydrogenic.empty() && y < last_label - 12) {   // the higher shells lie too close to be named
            last_label = y;
            ink(cr, 0.6);
            const std::string& label = s.orbitals[static_cast<std::size_t>(l.orbitals[0])].label;
            write(cr, "n = " + label.substr(0, 1), x0 + 20 + n * (width + 6), y, 10.5, 0);
        }
    }
    ink(cr, 0.55);
    write(cr, "eV", 6, 9, 10.5, 0);
    if (below_) write(cr, std::to_string(below_) + " lower", x0 + 16, h - 5, 10, 0);
    if (above_) write(cr, std::to_string(above_) + " higher", x0 + 16, 6, 10, 0);
}

void LevelDiagram::click(double x, double y, double w, double h) {
    const Level* best = nullptr;
    for (const Level& l : shown_)
        if (!best || std::fabs(place(l.energy, h) - y) < std::fabs(place(best->energy, h) - y)) best = &l;
    if (!best) return;
    const double n = static_cast<double>(best->orbitals.size()), width = std::min(40.0, (w - 46 - 62) / n - 6);
    const int slot = static_cast<int>(std::floor((x - 46 - 16) / (width + 6)));
    chosen_(best->orbitals[static_cast<std::size_t>(std::max(0, std::min(slot, static_cast<int>(n) - 1)))]);
}

// ------------------------------------------------------------------------------------- energies of a sequence

EnergyChart::EnergyChart(std::function<void(int)> chosen) : Chart(132), chosen_(std::move(chosen)) {
    gtk_accessible_update_property(GTK_ACCESSIBLE(area_), GTK_ACCESSIBLE_PROPERTY_LABEL, "Energy along the sequence", -1);
}

void EnergyChart::set(const Sequence* s) {
    energy_.clear();
    double lowest = 1e300;
    if (s)
        for (const Frame& f : s->frames) {
            energy_.push_back(f.energy);
            if (has(f.energy)) lowest = std::min(lowest, f.energy);
        }
    for (double& e : energy_) e = (e - lowest) * 2625.4996394799;   // kJ/mol
    if (lowest > 1e299) energy_.clear();
    gtk_widget_set_visible(area_, energy_.size() > 1);
    redraw();
}

void EnergyChart::at(double p) {
    position_ = p;
    redraw();
}

void EnergyChart::draw(cairo_t* cr, double w, double h) {
    if (energy_.size() < 2) return;
    double highest = 0;
    for (double e : energy_)
        if (has(e)) highest = std::max(highest, e);
    highest = std::max(highest, 1e-6);
    const double x0 = 12, x1 = w - 12, y0 = h - 14, y1 = 24;
    const auto X = [&](double k) { return x0 + k / static_cast<double>(energy_.size() - 1) * (x1 - x0); };
    const auto Y = [&](double e) { return y0 - e / highest * (y0 - y1); };
    ink(cr, 0.16);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, x0, y0 + 0.5);
    cairo_line_to(cr, x1, y0 + 0.5);
    cairo_stroke(cr);
    accent(cr, 0.9);
    cairo_set_line_width(cr, 1.8);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    bool pen = false;
    for (std::size_t k = 0; k < energy_.size(); ++k) {
        if (!has(energy_[k])) {
            pen = false;
            continue;
        }
        if (pen) cairo_line_to(cr, X(static_cast<double>(k)), Y(energy_[k]));
        else cairo_move_to(cr, X(static_cast<double>(k)), Y(energy_[k]));
        pen = true;
    }
    cairo_stroke(cr);
    if (energy_.size() <= 60)
        for (std::size_t k = 0; k < energy_.size(); ++k)
            if (has(energy_[k])) {
                cairo_arc(cr, X(static_cast<double>(k)), Y(energy_[k]), 2.4, 0, 2 * G_PI);
                cairo_fill(cr);
            }
    const std::size_t k = std::min(static_cast<std::size_t>(position_), energy_.size() - 1), n = std::min(k + 1, energy_.size() - 1);
    const double t = position_ - static_cast<double>(k), e = energy_[k] + (energy_[n] - energy_[k]) * t;
    if (has(e)) {
        ink(cr, 0.3);
        cairo_set_line_width(cr, 1);
        cairo_move_to(cr, X(position_), y1 - 6);
        cairo_line_to(cr, X(position_), y0);
        cairo_stroke(cr);
        accent(cr);
        cairo_arc(cr, X(position_), Y(e), 5, 0, 2 * G_PI);
        cairo_fill(cr);
        ink(cr, 0.9);
        write(cr, pretty(e, highest < 10 ? 3 : 1) + " kJ/mol", x1, 9, 10.5, 1, true);
    }
    ink(cr, 0.6);
    write(cr, "Relative energy", x0, 9, 10.5, 0);
}

void EnergyChart::click(double x, double, double w, double) {
    if (energy_.size() < 2) return;
    chosen_(static_cast<int>(std::lround(clamp((x - 12) / std::max(w - 24, 1.0), 0, 1) * static_cast<double>(energy_.size() - 1))));
}

// ------------------------------------------------------------------------------------- infrared spectrum

SpectrumChart::SpectrumChart(std::function<void(int)> chosen) : Chart(132), chosen_(std::move(chosen)) {
    gtk_accessible_update_property(GTK_ACCESSIBLE(area_), GTK_ACCESSIBLE_PROPERTY_LABEL, "Infrared spectrum", -1);
}

void SpectrumChart::set(const Vibrations* v) {
    lines_.clear();
    intensities_ = false;
    top_ = 1000;
    if (v) {
        for (const NormalMode& m : v->modes) intensities_ = intensities_ || (has(m.ir_intensity) && m.ir_intensity > 0);
        for (const NormalMode& m : v->modes) {
            lines_.emplace_back(m.wavenumber, intensities_ ? (has(m.ir_intensity) ? m.ir_intensity : 0) : 1);
            top_ = std::max(top_, m.wavenumber * 1.06);
        }
    }
    top_ = std::ceil(top_ / 500) * 500;
    redraw();
}

void SpectrumChart::select(int k) {
    selected_ = k;
    redraw();
}

void SpectrumChart::draw(cairo_t* cr, double w, double h) {
    if (lines_.empty()) return;
    const double x0 = 12, x1 = w - 12, y0 = h - 20, y1 = 22;
    // imaginary modes left of zero
    double low = 0;
    for (const auto& l : lines_) low = std::min(low, l.first * 1.1);
    const auto X = [&](double v) { return x0 + (v - low) / (top_ - low) * (x1 - x0); };
    double strongest = 1e-9;
    for (const auto& l : lines_) strongest = std::max(strongest, l.second);
    ink(cr, 0.16);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, x0, y0 + 0.5);
    cairo_line_to(cr, x1, y0 + 0.5);
    cairo_stroke(cr);
    if (intensities_) {
        std::vector<double> y;
        double most = 1e-9;
        const double half = std::max(10.0, 1.2 * (top_ - low) / (x1 - x0));
        for (double x = x0; x <= x1; x += 1) {
            const double v = low + (x - x0) / (x1 - x0) * (top_ - low);
            double s = 0;
            for (const auto& l : lines_)
                if (l.first > 0) s += l.second / (1 + (v - l.first) * (v - l.first) / (half * half));
            y.push_back(s);
            most = std::max(most, s);
        }
        cairo_move_to(cr, x0, y0);
        for (std::size_t k = 0; k < y.size(); ++k) cairo_line_to(cr, x0 + static_cast<double>(k), y0 - y[k] / most * (y0 - y1));
        cairo_line_to(cr, x1, y0);
        cairo_close_path(cr);
        accent(cr, 0.18);
        cairo_fill_preserve(cr);
        accent(cr, 0.55);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    for (std::size_t k = 0; k < lines_.size(); ++k) {
        const bool chosen = static_cast<int>(k) == selected_;
        const double x = X(lines_[k].first), t = std::max(lines_[k].second / strongest, 0.03);
        if (chosen) cairo_set_source_rgb(cr, 1.0, 0.58, 0.0);
        else accent(cr, 0.9);
        cairo_set_line_width(cr, chosen ? 3 : 1.6);
        cairo_move_to(cr, x, y0);
        cairo_line_to(cr, x, y0 - (chosen ? std::max(t, 0.12) : t) * (y0 - y1));
        cairo_stroke(cr);
    }
    ink(cr, 0.6);
    write(cr, intensities_ ? "IR spectrum" : "Wavenumbers", x0, 8, 10.5, 0);
    write(cr, "cm⁻¹", x1, 8, 10.5, 1);
    const double step = top_ > 2500 ? 1000 : 500;
    for (double v = 0; v <= top_ + 1; v += step) write(cr, std::to_string(static_cast<int>(v)), X(v), h - 8, 10, v == 0 && low == 0 ? 0 : (v + step > top_ + 1 && X(v) > x1 - 10 ? 1 : 0.5));
}

void SpectrumChart::click(double x, double, double w, double) {
    if (lines_.empty()) return;
    double low = 0;
    for (const auto& l : lines_) low = std::min(low, l.first * 1.1);
    const double v = low + (x - 12) / std::max(w - 24, 1.0) * (top_ - low);
    int best = 0;
    for (std::size_t k = 1; k < lines_.size(); ++k)
        if (std::fabs(lines_[k].first - v) < std::fabs(lines_[static_cast<std::size_t>(best)].first - v)) best = static_cast<int>(k);
    chosen_(best);
}
