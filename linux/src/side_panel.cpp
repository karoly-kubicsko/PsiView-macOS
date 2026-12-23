// The panel on the left: the molecule, its orbitals, its motion.
#include <algorithm>
#include <cmath>

#include "psiview/chemistry.h"
#include "psiview/elements.h"
#include "psiview/readers.h"
#include "psiview/text.h"
#include "window.h"

using namespace psiview;

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

// A page: what stands at the top (it scrolls if there is no room) and a list that takes the rest and scrolls by itself
GtkWidget* page(GtkWidget* top, GtkWidget* list, GtkWidget* title = nullptr) {
    GtkWidget* above = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(above), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(above), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(above), top);
    GtkWidget* below = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(below), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(below), 150);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(below), list);
    gtk_widget_set_vexpand(below, TRUE);
    gtk_widget_set_margin_start(below, 6);
    gtk_widget_set_margin_end(below, 6);
    gtk_widget_set_margin_bottom(below, 10);
    GtkWidget* p = ui::column(6, {above, title, below});
    // the list goes with its heading
    g_object_bind_property(list, "visible", below, "visible", G_BINDING_SYNC_CREATE);
    if (title) {
        gtk_widget_set_margin_top(title, 6);
        gtk_widget_set_margin_start(title, 15);
        gtk_widget_set_margin_end(title, 15);
        g_object_bind_property(list, "visible", title, "visible", G_BINDING_SYNC_CREATE);
    }
    return p;
}

void inset(GtkWidget* w) {
    gtk_widget_set_margin_start(w, 12);
    gtk_widget_set_margin_end(w, 12);
}

// A row of texts; the k-th is found again by its number
GtkWidget* cells(const std::vector<std::pair<int, float>>& columns) {
    GtkWidget* r = ui::line(8);
    for (std::size_t k = 0; k < columns.size(); ++k) {
        GtkWidget* l = ui::text("", {"numeric"}, columns[k].second);
        if (columns[k].first > 0) gtk_label_set_width_chars(GTK_LABEL(l), columns[k].first);
        else gtk_widget_set_hexpand(l, TRUE);
        gtk_box_append(GTK_BOX(r), l);
    }
    return r;
}
GtkWidget* cell(GtkWidget* row, int k) {
    GtkWidget* c = gtk_widget_get_first_child(row);
    while (k-- > 0 && c) c = gtk_widget_get_next_sibling(c);
    return c;
}
void put(GtkWidget* row, int k, const std::string& s) { gtk_label_set_text(GTK_LABEL(cell(row, k)), s.c_str()); }
void mark(GtkWidget* w, const char* css, bool on) { on ? gtk_widget_add_css_class(w, css) : gtk_widget_remove_css_class(w, css); }

}  // namespace

void Window::build_side_panel() {
    pages_ = std::make_unique<ui::Capsule>(std::vector<std::string>{"Molecule", "Orbitals", "Motion"}, [this](int k) { set_page(k); });
    stack_ = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack_), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(stack_), 140);
    gtk_stack_set_hhomogeneous(GTK_STACK(stack_), TRUE);
    gtk_widget_set_vexpand(stack_, TRUE);
    gtk_stack_add_named(GTK_STACK(stack_), molecule_page(), "0");
    gtk_stack_add_named(GTK_STACK(stack_), orbitals_page(), "1");
    gtk_stack_add_named(GTK_STACK(stack_), motion_page(), "2");
    side_pane_ = ui::column(12, {pages_->widget(), stack_});
    for (GtkWidget* w : {pages_->widget()}) {
        gtk_widget_set_margin_top(w, 12);
        gtk_widget_set_margin_start(w, 12);
        gtk_widget_set_margin_end(w, 12);
    }
    gtk_widget_set_size_request(side_pane_, 296, -1);
    gtk_widget_set_overflow(side_pane_, GTK_OVERFLOW_HIDDEN);
    add_glass(side_pane_, 22);
    side_ = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(side_), GTK_REVEALER_TRANSITION_TYPE_SLIDE_RIGHT);
    gtk_revealer_set_transition_duration(GTK_REVEALER(side_), 260);
    gtk_revealer_set_child(GTK_REVEALER(side_), side_pane_);
    gtk_revealer_set_reveal_child(GTK_REVEALER(side_), app_.side_panel);
    gtk_widget_set_halign(side_, GTK_ALIGN_START);
    gtk_widget_set_margin_start(side_, 12);
    gtk_widget_set_margin_top(side_, 58);
    gtk_widget_set_margin_bottom(side_, 12);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), side_);
}

void Window::set_page(int page) {
    page_ = page;
    pages_->set(page);
    gtk_stack_set_visible_child_name(GTK_STACK(stack_), std::to_string(page).c_str());
    if (!doc_) return;
    if (page == 2) {
        if (!doc_->sequences.empty() && viewer_.mode() < 0) show_sequence(sequences_->get(), viewer_.sequence() >= 0 ? viewer_.position() : static_cast<double>(doc_->sequences[idx(sequences_->get())].frames.size() - 1));
        else if (!doc_->vibrations.modes.empty() && viewer_.mode() < 0) show_mode(0);
    } else if (viewer_.sequence() >= 0 || viewer_.mode() >= 0) {
        viewer_.show_molecule();
        viewer_.reset_view();
    }
    update_playback();
    request();
}

// ------------------------------------------------------------------------------------- molecule

GtkWidget* Window::molecule_page() {
    about_ = ui::column(0);
    warnings_ = ui::column(6);
    atoms_title_ = ui::text("", {"list-title"});
    nucleus_ = gtk_spin_button_new_with_range(1, 54, 1);
    ui::on(nucleus_, "value-changed", [this] {
        if (syncing_ || !doc_ || doc_->orbitals.nuclear_charge == 0) return;
        const int Z = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(nucleus_));
        const std::string label = choice_ && choice_->kind == FieldKind::orbital ? doc_->orbitals.sets[0].orbitals[idx(choice_->b)].label : "1s";
        show_document(std::make_shared<Document>(hydrogen_document(Z, 7)), label);
        set_page(0);
    });
    nucleus_group_ = ui::group("One electron and a nucleus", {ui::row("Nuclear charge Z", nucleus_)});
    atoms_ = std::make_unique<ui::List>(
        [] { return cells({{4, 0}, {0, 1}, {0, 1}, {0, 1}}); },
        [this](GtkWidget* row, int k) {
            if (!doc_ || idx(k) >= doc_->atoms.size()) return;
            const Vec3 r = doc_->positions[idx(k)] * kBohrInAngstrom;
            put(row, 0, doc_->atom_name(idx(k)));
            for (int c = 0; c < 3; ++c) {
                put(row, c + 1, pretty(r[c], 4));
                mark(cell(row, c + 1), "small-text", true);
                mark(cell(row, c + 1), "dim", true);
            }
        },
        [this](int k) {
            viewer_.select({k});
            update_measurement();
            request();
        });
    GtkWidget* content = ui::column(12, {about_, nucleus_group_, warnings_});
    inset(content);
    return page(content, atoms_->widget(), atoms_title_);
}

void Window::fill_molecule() {
    ui::clear(about_);
    ui::clear(warnings_);
    const bool hydrogenic = doc_ && doc_->orbitals.nuclear_charge > 0;
    gtk_widget_set_visible(nucleus_group_, hydrogenic);
    atoms_->set_count(doc_ ? static_cast<int>(doc_->atoms.size()) : 0);
    if (!doc_) return;
    syncing_ = true;
    if (hydrogenic) gtk_spin_button_set_value(GTK_SPIN_BUTTON(nucleus_), doc_->orbitals.nuclear_charge);
    syncing_ = false;
    std::vector<GtkWidget*> rows;
    const auto add = [&](const std::string& name, const std::string& value) {
        if (value.empty()) return;
        GtkWidget* v = ui::text(value, {"numeric"}, 1);
        gtk_label_set_selectable(GTK_LABEL(v), TRUE);
        gtk_widget_set_can_focus(v, FALSE);
        gtk_widget_set_tooltip_text(v, value.c_str());
        GtkWidget* r = ui::line(10, {ui::text(name, {"dim"}), v});
        gtk_widget_set_hexpand(v, TRUE);
        gtk_widget_add_css_class(r, "row-line");
        rows.push_back(r);
    };
    if (doc_->title != doc_->formula()) add("Formula", doc_->formula());
    add("Atoms", std::to_string(doc_->atoms.size()));
    if (doc_->has_charge && !hydrogenic) {
        add("Charge", doc_->charge > 0 ? "+" + std::to_string(doc_->charge) : pretty(doc_->charge, 0));
        static const char* const names[] = {"", "singlet", "doublet", "triplet", "quartet", "quintet", "sextet", "septet"};
        add("Multiplicity", std::to_string(doc_->multiplicity) + (doc_->multiplicity > 0 && doc_->multiplicity < 8 ? std::string(" (") + names[doc_->multiplicity] + ")" : ""));
    }
    add("Level", doc_->level);
    for (const auto& [name, value] : doc_->properties) add(name, value);
    if (doc_->orbitals.basis.size) add("Basis functions", std::to_string(doc_->orbitals.basis.size));
    add("Format", doc_->format);
    if (doc_->program != "ΨView") add("Program", doc_->program);
    gtk_box_append(GTK_BOX(about_), ui::group("", rows));
    for (const std::string& w : doc_->warnings) gtk_box_append(GTK_BOX(warnings_), ui::wrapped(w, {"warning-text"}));
    gtk_label_set_text(GTK_LABEL(atoms_title_), "Coordinates (Å)");
}

// ------------------------------------------------------------------------------------- orbitals

GtkWidget* Window::orbitals_page() {
    fields_box_ = ui::column(2);
    sets_ = std::make_unique<ui::Choice>(std::vector<std::string>{""}, 0, [this](int k) { set_orbital_set(k); });
    gtk_widget_set_hexpand(sets_->widget(), TRUE);
    sets_row_ = sets_->widget();
    ui::name(sets_row_, "Set of orbitals");
    set_note_ = ui::wrapped("", {"note"});
    levels_ = std::make_unique<LevelDiagram>([this](int k) { show_field(FieldChoice{FieldKind::orbital, set_, k}); });
    levels_group_ = ui::group("", {levels_->widget()});
    orbitals_ = std::make_unique<ui::List>(
        [] { return cells({{3, 1}, {0, 0}, {9, 1}, {4, 1}}); },
        [this](GtkWidget* row, int k) {
            if (!doc_ || idx(set_) >= doc_->orbitals.sets.size()) return;
            const OrbitalSet& s = doc_->orbitals.sets[idx(set_)];
            if (idx(k) >= s.orbitals.size()) return;
            const Orbital& o = s.orbitals[idx(k)];
            put(row, 0, std::to_string(o.number));
            put(row, 1, !o.label.empty() ? o.label : o.symmetry);
            const bool energy = has(o.energy);
            put(row, 2, energy ? pretty(o.energy * kHartreeInEV, 3) : (s.natural ? pretty(o.occupation, 5) : ""));
            put(row, 3, energy && s.hydrogenic.empty() ? pretty(o.occupation, std::fabs(o.occupation - std::round(o.occupation)) > 1e-3 ? 2 : 0) : "");
            mark(cell(row, 0), "dim", true);
            mark(cell(row, 1), "strong", true);
            mark(cell(row, 1), "frontier", o.label == "HOMO" || o.label == "LUMO");
            mark(cell(row, 3), "dim", true);
            gtk_widget_set_opacity(row, o.occupation > 0 || !s.hydrogenic.empty() ? 1 : 0.78);
            std::string tip = o.label.empty() ? "" : o.label + "\n";
            if (energy) tip += "ε = " + pretty(o.energy, 6) + " Eₕ = " + pretty(o.energy * kHartreeInEV, 4) + " eV";
            gtk_widget_set_tooltip_text(row, tip.c_str());
        },
        [this](int k) { show_field(FieldChoice{FieldKind::orbital, set_, k}); });
    no_orbitals_ = ui::wrapped("This file has no orbitals. ΨLab writes them into its output files (.out); Gaussian into formatted checkpoint files (.fchk); ORCA, Psi4 and others into Molden files.", {"note"});
    orbitals_box_ = ui::column(10, {sets_row_, set_note_, levels_group_});
    GtkWidget* content = ui::column(10, {fields_box_, orbitals_box_, no_orbitals_});
    inset(content);
    return page(content, orbitals_->widget());
}

void Window::fill_orbitals() {
    ui::clear(fields_box_);
    field_buttons_.clear();
    set_ = 0;
    const bool any = doc_ && !doc_->orbitals.sets.empty();
    gtk_widget_set_visible(orbitals_box_, any);
    gtk_widget_set_visible(orbitals_->widget(), any);
    gtk_widget_set_visible(no_orbitals_, doc_ && !any && doc_->volumes.empty());
    if (!doc_) return;
    const auto button = [&](const std::string& title, const FieldChoice& c) {
        GtkWidget* b = gtk_toggle_button_new();
        gtk_button_set_child(GTK_BUTTON(b), ui::text(title));
        for (const char* css : {"flat", "field-button"}) gtk_widget_add_css_class(b, css);
        ui::on(b, "toggled", [this, b, c] {
            if (syncing_) return;
            show_field(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b)) ? std::optional<FieldChoice>(c) : std::nullopt);
        });
        gtk_box_append(GTK_BOX(fields_box_), b);
        field_buttons_.emplace_back(b, c);
    };
    for (std::size_t k = 0; k < doc_->volumes.size(); ++k) button(doc_->volumes[k]->title, {FieldKind::volume, static_cast<int>(k), 0});
    for (const DerivedField& f : derived_fields(*doc_)) button(f.title, f.choice);
    gtk_widget_set_visible(fields_box_, !field_buttons_.empty());
    if (!any) return;
    std::vector<std::string> names;
    for (const OrbitalSet& s : doc_->orbitals.sets) names.push_back(s.title);
    syncing_ = true;
    sets_->set_names(names, 0);
    syncing_ = false;
    gtk_widget_set_visible(sets_row_, names.size() > 1);
    set_orbital_set(0);
}

void Window::set_orbital_set(int k) {
    if (!doc_ || k < 0 || idx(k) >= doc_->orbitals.sets.size()) return;
    set_ = k;
    sets_->set(k);
    const OrbitalSet& s = doc_->orbitals.sets[idx(k)];
    bool energies = false;
    for (const Orbital& o : s.orbitals) energies = energies || has(o.energy);
    gtk_widget_set_visible(levels_group_, energies);
    gtk_widget_set_visible(set_note_, !s.note.empty());
    gtk_label_set_text(GTK_LABEL(set_note_), s.note.c_str());
    orbitals_->set_count(static_cast<int>(s.orbitals.size()));
    const int selected = choice_ && choice_->kind == FieldKind::orbital && choice_->a == k ? choice_->b : -1;
    levels_->set(doc_, k, selected);
    orbitals_->select(selected);
    if (selected < 0) {   // the frontier orbitals are what one looks for
        int home = 0;
        for (std::size_t i = 0; i < s.orbitals.size(); ++i)
            if (s.orbitals[i].label == "HOMO") home = static_cast<int>(i);
        orbitals_->reveal(std::min(home + 4, static_cast<int>(s.orbitals.size()) - 1));
    }
    if (choice_ && choice_->kind == FieldKind::orbital && choice_->a != k) {
        // the orbital with the same place in the other set, so that the two can be compared
        int homo = 0;
        for (std::size_t i = 0; i < s.orbitals.size(); ++i)
            if (s.orbitals[i].label == "HOMO") homo = static_cast<int>(i);
        const std::string label = doc_->orbitals.sets[idx(choice_->a)].orbitals[idx(choice_->b)].label;
        for (std::size_t i = 0; i < s.orbitals.size(); ++i)
            if (!label.empty() && s.orbitals[i].label == label) homo = static_cast<int>(i);
        show_field(FieldChoice{FieldKind::orbital, k, homo});
    }
}

// ------------------------------------------------------------------------------------- motion

GtkWidget* Window::motion_page() {
    sequences_ = std::make_unique<ui::Choice>(std::vector<std::string>{""}, 0, [this](int k) { show_sequence(k, 0); });
    energies_ = std::make_unique<EnergyChart>([this](int k) { show_sequence(sequences_->get(), k); });
    sequence_title_ = ui::text("", {"group-title"});
    sequence_group_ = ui::column(8, {sequence_title_, sequences_->widget(), ui::group("", {energies_->widget()})});
    spectrum_ = std::make_unique<SpectrumChart>([this](int k) {
        show_mode(k);
        modes_->select(k);
    });
    modes_ = std::make_unique<ui::List>(
        [] { return cells({{3, 1}, {0, 0}, {9, 1}, {7, 1}}); },
        [this](GtkWidget* row, int k) {
            if (!doc_ || idx(k) >= doc_->vibrations.modes.size()) return;
            const NormalMode& m = doc_->vibrations.modes[idx(k)];
            put(row, 0, std::to_string(k + 1));
            put(row, 1, unicode_formula(m.symmetry));
            put(row, 2, m.imaginary() ? pretty(-m.wavenumber, 1) + "i" : pretty(m.wavenumber, 1));
            put(row, 3, has(m.ir_intensity) ? pretty(m.ir_intensity, 1) : "");
            mark(cell(row, 0), "dim", true);
            mark(cell(row, 1), "dim", true);
            mark(cell(row, 2), "imaginary", m.imaginary());
            mark(cell(row, 3), "dim", true);
            std::string tip = pretty(m.wavenumber, 2) + " cm⁻¹";
            if (has(m.ir_intensity)) tip += "\nIR intensity " + pretty(m.ir_intensity, 2) + " km/mol";
            if (has(m.reduced_mass)) tip += "\nReduced mass " + pretty(m.reduced_mass, 4) + " u";
            if (has(m.force_constant)) tip += "\nForce constant " + pretty(m.force_constant, 4) + " mdyn/Å";
            gtk_widget_set_tooltip_text(row, tip.c_str());
        },
        [this](int k) { show_mode(k); });
    GtkWidget* head = cells({{3, 1}, {0, 0}, {9, 1}, {7, 1}});
    put(head, 1, "Mode");
    put(head, 2, "cm⁻¹");
    put(head, 3, "km/mol");
    for (int k = 0; k < 4; ++k) gtk_widget_add_css_class(cell(head, k), "list-title");
    modes_group_ = ui::column(8, {ui::text("Normal modes", {"group-title"}), ui::group("", {spectrum_->widget()})});
    no_motion_ = ui::wrapped("This file has one geometry and no normal modes. Optimisations, scans, trajectories and frequency calculations have more to show here.", {"note"});
    GtkWidget* content = ui::column(14, {sequence_group_, modes_group_, no_motion_});
    inset(content);
    return page(content, modes_->widget(), head);
}

void Window::fill_motion() {
    const bool sequences = doc_ && !doc_->sequences.empty(), modes = doc_ && !doc_->vibrations.modes.empty();
    gtk_widget_set_visible(sequence_group_, sequences);
    gtk_widget_set_visible(modes_group_, modes);
    gtk_widget_set_visible(modes_->widget(), modes);
    gtk_widget_set_visible(no_motion_, doc_ && !sequences && !modes);
    modes_->set_count(modes ? static_cast<int>(doc_->vibrations.modes.size()) : 0);
    spectrum_->set(modes ? &doc_->vibrations : nullptr);
    spectrum_->select(-1);
    std::vector<std::string> names;
    if (sequences)
        for (const Sequence& s : doc_->sequences) names.push_back(s.title + (s.parameter.empty() ? "" : " " + s.parameter) + " (" + std::to_string(s.frames.size()) + ")");
    sequences_->set_names(names, 0);
    // one sequence needs no choice, only its name
    gtk_widget_set_visible(sequences_->widget(), names.size() > 1);
    gtk_widget_set_visible(sequence_title_, names.size() == 1);
    if (names.size() == 1) gtk_label_set_text(GTK_LABEL(sequence_title_), names[0].c_str());
    energies_->set(sequences ? &doc_->sequences[0] : nullptr);
}

void Window::show_sequence(int k, double position) {
    if (!doc_ || k < 0 || idx(k) >= doc_->sequences.size()) return;
    const bool other = viewer_.sequence() != k;
    viewer_.show_frame(k, position);
    if (other) {
        energies_->set(&doc_->sequences[idx(k)]);
        viewer_.reset_view();
    }
    modes_->select(-1);
    spectrum_->select(-1);
    update_playback();
    request();
}

void Window::show_mode(int k) {
    const bool first = viewer_.mode() < 0;
    viewer_.show_mode(k);
    spectrum_->select(k);
    if (first) {
        modes_->select(k);
        viewer_.reset_view();
    }
    update_playback();
    request();
}

void Window::fill_side_panel() {
    fill_molecule();
    fill_orbitals();
    fill_motion();
}
