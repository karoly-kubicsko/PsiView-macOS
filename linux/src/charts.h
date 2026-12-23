// The drawings of the side panel: orbital energies, the energy along a sequence, the infrared spectrum.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <vector>

#include "psiview/document.h"

class Chart {
public:
    explicit Chart(int height);
    virtual ~Chart() = default;
    GtkWidget* widget() const { return area_; }
    void redraw() { gtk_widget_queue_draw(area_); }

protected:
    virtual void draw(cairo_t* cr, double w, double h) = 0;
    virtual void click(double x, double y, double w, double h) = 0;

    // the colour of the text of the theme, and the accent colour
    void ink(cairo_t* cr, double alpha) const;
    void accent(cairo_t* cr, double alpha = 1) const;
    void write(cairo_t* cr, const std::string& s, double x, double y, double size, double align, bool bold = false) const;   // align 0 left, 0.5, 1 right
    GtkWidget* area_;
};

// Orbital energies as ΨLab draws them: occupied levels with their electrons, equal energies side by side, HOMO and LUMO
// marked; from 1.2 E_h below the HOMO to 0.8 E_h above the LUMO, the others counted at the ends.
class LevelDiagram final : public Chart {
public:
    explicit LevelDiagram(std::function<void(int)> chosen);
    void set(std::shared_ptr<const psiview::Document> d, int set, int selected);
    void select(int k);

private:
    struct Level {
        double energy;
        std::vector<int> orbitals;
    };
    void draw(cairo_t* cr, double w, double h) override;
    void click(double x, double y, double w, double h) override;
    double place(double energy, double h) const;
    std::shared_ptr<const psiview::Document> doc_;
    int set_ = 0, selected_ = -1;
    double low_ = -1, high_ = 1;
    std::vector<Level> shown_;
    int below_ = 0, above_ = 0;
    std::function<void(int)> chosen_;
};

// The energies of the frames, in kJ/mol above the lowest one.
class EnergyChart final : public Chart {
public:
    explicit EnergyChart(std::function<void(int)> chosen);
    void set(const psiview::Sequence* s);
    void at(double position);

private:
    void draw(cairo_t* cr, double w, double h) override;
    void click(double x, double y, double w, double h) override;
    std::vector<double> energy_;
    double position_ = 0;
    std::function<void(int)> chosen_;
};

// Lines at the wavenumbers with their intensities, under them the sum of Lorentz curves (half width 10 cm⁻¹).
class SpectrumChart final : public Chart {
public:
    explicit SpectrumChart(std::function<void(int)> chosen);
    void set(const psiview::Vibrations* v);
    void select(int k);

private:
    void draw(cairo_t* cr, double w, double h) override;
    void click(double x, double y, double w, double h) override;
    std::vector<std::pair<double, double>> lines_;   // wavenumber, intensity (1 without intensities)
    double top_ = 4000;
    bool intensities_ = false;
    int selected_ = -1;
    std::function<void(int)> chosen_;
};
