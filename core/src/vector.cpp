// A picture is a smooth function of the place on the screen, except where the line of sight begins to meet something else. So it
// can be drawn with areas: `Mosaic` samples it on a grid, finds those edges exactly with further lines of sight, cuts what lies
// between them into bands of nearly one colour, and paints one after the other. Every band reaches a little under those painted
// after it, so that a viewer that smooths the edges of areas never lets shine through what lies behind.
#include "psiview/vector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>

#include "psiview/elements.h"
#include "psiview/trace.h"
#include "strokes.h"

namespace psiview {

namespace {

using Index = std::uint32_t;
constexpr int kUnder = 6;               // steps of the grid that a band reaches under later ones: a pixel in a picture 300 wide
constexpr double kStep = 4.0 / 255;     // between the colours of two bands (their distance in sRGB)
constexpr double kThinnest = 1.3;       // the width of a band in steps of the grid, at least on the average
constexpr std::size_t kCrumb = 14;      // nodes: smaller pieces of a band become a part of its neighbours

using Tint = std::array<float, 3>;

double part(const Tint& a, const Vec3& axis) { return static_cast<double>(a[0]) * axis.x + static_cast<double>(a[1]) * axis.y + static_cast<double>(a[2]) * axis.z; }

Index mixed(Index code, int part) { return (code ^ static_cast<Index>(part + 1)) * 16777619u + 97u; }

// What a line of sight sees: the translucent things alone, or the solid one through those in front of it. 0: nothing
Index code_of(const Sight& s, bool solid) {
    if (solid && s.solid.part < 0) return 0;
    if (!solid && s.veils.empty()) return 0;
    Index code = solid ? mixed(2166136261u, s.solid.part) : 2166136261u;
    for (const Veil& v : s.veils)
        if (!solid || v.depth < s.solid.depth) code = mixed(code, v.part);
    return code ? code : 1;
}

// A band: an area of nearly one colour
struct Band {
    Index code = 0;                     // of the region it belongs to
    int first = 0, second = 0;          // its number along the first and the second axis of the colours in the region
    double low = -1e300, second_low = -1e300;
    Vec3 axis, second_axis;
    Tint colour{};
    std::size_t begin = 0, end = 0;     // its nodes
};

class Mosaic {
public:
    // `look`: the code of what is seen at a place
    Mosaic(double width, double height, double nodes, std::function<Index(double, double)> look, const Task* task) : look_(std::move(look)), task_(task) {
        step_ = std::sqrt(width * height / nodes);
        // not on places that symmetry distinguishes, such as the middle of the picture
        left_ = -2.137 * step_;
        top_ = -2.291 * step_;
        columns_ = static_cast<int>(std::ceil((width - 2 * left_) / step_)) + 1;
        rows_ = static_cast<int>(std::ceil((height - 2 * top_) / step_)) + 1;
        codes.assign(size(), 0);
        colours.assign(size(), Tint{});
    }

    std::vector<Index> codes;
    std::vector<Tint> colours;

    std::size_t size() const { return static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_); }
    int columns() const { return columns_; }
    int rows() const { return rows_; }
    double step() const { return step_; }
    double x(std::size_t column) const { return left_ + static_cast<double>(column) * step_; }
    double y(std::size_t row) const { return top_ + static_cast<double>(row) * step_; }

    void find_edges();
    // The areas of the regions in the order given (each a list of codes, painted together under one name). `beyond`: they also
    // reach a little over the edge to where there is nothing, which a mask then cuts away.
    using Group = std::pair<std::string, std::vector<Index>>;
    std::vector<Shape> paint(const std::vector<Group>& groups, const std::vector<Tint>& colours, bool beyond);
    // Lines along the edges between nodes with different `keys` (0: nothing) where `drawn` says so for the node inside and the
    // one outside: the points, and the nodes inside.
    struct Border {
        std::vector<Point> points;
        std::vector<std::uint32_t> nodes;
    };
    std::vector<Border> borders(const std::vector<Index>& keys, const std::function<bool(std::size_t, std::size_t)>& drawn) const;

private:
    enum class Kind : std::uint8_t { edge, level, hidden };
    struct Knot {
        Point p;
        Kind kind;
    };
    Point place(std::size_t node) const { return {x(node % static_cast<std::size_t>(columns_)), y(node / static_cast<std::size_t>(columns_))}; }
    void sweep_up(const std::vector<Band>& bands);
    void list_nodes(std::vector<Band>& bands, std::vector<std::uint32_t>& order) const;
    void cut(std::vector<std::uint32_t>& nodes, Index code, const std::vector<Tint>& colours, std::vector<Band>& bands, std::vector<std::uint32_t>& order);
    std::vector<double> levels(const std::uint32_t* begin, const std::uint32_t* end, double step, double thinnest);
    Path outline(int band, const std::vector<Band>& bands, const std::vector<std::uint32_t>& order, const std::vector<Tint>& colours, bool beyond);
    void smooth(std::vector<Knot>& loop, Path& path) const;

    const std::function<Index(double, double)> look_;
    const Task* task_;
    double step_ = 1, left_ = 0, top_ = 0;
    int columns_ = 0, rows_ = 0;
    // for the edge from a node to the next one in its row (2 k) or column (2 k + 1): where the region of the first node ends and
    // that of the second begins, from 0 to 1
    std::vector<float> ends_, begins_;
    std::vector<std::int32_t> labels_;      // the band of a node, -1: none
    std::vector<float> value_;
    std::vector<std::uint32_t> member_;     // scratch of cut() and levels()
    std::uint32_t round_ = 0;
};

void Mosaic::find_edges() {
    ends_.assign(2 * size(), -1);
    begins_.assign(2 * size(), -1);
    const std::size_t columns = static_cast<std::size_t>(columns_);
    parallel_for(static_cast<std::size_t>(rows_), 4, [&](std::size_t b, std::size_t e) {
        check(task_);
        for (std::size_t j = b; j < e; ++j)
            for (std::size_t i = 0; i < columns; ++i) {
                const std::size_t n = j * columns + i;
                for (const bool down : {false, true}) {
                    if (down ? j + 1 >= static_cast<std::size_t>(rows_) : i + 1 >= columns) continue;
                    const std::size_t m = down ? n + columns : n + 1;
                    if (codes[n] == codes[m]) continue;
                    const Point p = place(n), d = place(m) - p;
                    const auto search = [&](Index code, double in, double out) {
                        for (int k = 0; k < 11; ++k) {
                            const double t = 0.5 * (in + out);
                            const Point q = p + d * t;
                            (look_(q.x, q.y) == code ? in : out) = t;
                        }
                        return static_cast<float>(0.5 * (in + out));
                    };
                    const float end = search(codes[n], 0, 1);
                    // most often the other region begins there
                    const Point q = p + d * std::min(1.0, static_cast<double>(end) + 0.002);
                    ends_[2 * n + down] = end;
                    begins_[2 * n + down] = look_(q.x, q.y) == codes[m] ? end : search(codes[m], 1, 0);
                }
            }
    });
}

// Where a set of nodes is cut, along one axis of its colours: every band at least `step` wide in colour, and not thinner on the
// page than the grid can show. (The length of a contour follows from the number of edges of the grid that it crosses.)
std::vector<double> Mosaic::levels(const std::uint32_t* begin, const std::uint32_t* end, double step, double thinnest) {
    std::vector<double> cuts;
    if (end - begin < 12) return cuts;
    float low = value_[*begin], high = low;
    for (const std::uint32_t* n = begin; n != end; ++n) {
        low = std::min(low, value_[*n]);
        high = std::max(high, value_[*n]);
    }
    const double range = static_cast<double>(high) - static_cast<double>(low);
    if (range < 1.5 * step) return cuts;
    const std::size_t bins = static_cast<std::size_t>(std::min(4000.0, std::ceil(8 * range / step)));
    const double wide = range / static_cast<double>(bins);
    std::vector<double> area(bins, 0), crossed(bins + 2, 0);
    const auto bin = [&](std::uint32_t n) { return std::min(bins - 1, static_cast<std::size_t>((static_cast<double>(value_[n]) - static_cast<double>(low)) / wide)); };
    ++round_;
    for (const std::uint32_t* n = begin; n != end; ++n) member_[*n] = round_;
    for (const std::uint32_t* n = begin; n != end; ++n) {
        const std::size_t b = bin(*n);
        ++area[b];
        for (const std::uint32_t m : {*n + 1, *n + static_cast<std::uint32_t>(columns_)}) {
            if (m >= size() || member_[m] != round_) continue;
            const std::size_t c = bin(m);
            ++crossed[std::min(b, c) + 1];
            --crossed[std::max(b, c) + 1];
        }
    }
    for (std::size_t k = 1; k < crossed.size(); ++k) crossed[k] += crossed[k - 1];
    std::size_t start = 0;
    double sum = 0;
    for (std::size_t b = 1; b < bins; ++b) {
        sum += area[b - 1];
        if (static_cast<double>(b - start) * wide < step || sum * 1.27 < thinnest * crossed[b]) continue;
        cuts.push_back(static_cast<double>(low) + static_cast<double>(b) * wide);
        start = b;
        sum = 0;
    }
    // what is left at the end belongs to the last band if it is thin
    const double rest = std::accumulate(area.begin() + static_cast<std::ptrdiff_t>(start), area.end(), 0.0);
    if (!cuts.empty() && (rest * 1.27 < 0.6 * thinnest * crossed[start] || static_cast<double>(bins - start) * wide < 0.4 * step)) cuts.pop_back();
    return cuts;
}

// The bands of a region: along the principal axis of its colours, and across it where they spread too
void Mosaic::cut(std::vector<std::uint32_t>& nodes, Index code, const std::vector<Tint>& colours, std::vector<Band>& bands, std::vector<std::uint32_t>& order) {
    const auto axis_of = [&](const std::uint32_t* begin, const std::uint32_t* end, const Vec3* without) {
        Vec3 mean;
        std::array<std::array<double, 3>, 3> m{};
        const auto colour = [&](std::uint32_t n) {
            Vec3 c{static_cast<double>(colours[n][0]), static_cast<double>(colours[n][1]), static_cast<double>(colours[n][2])};
            return without ? c - *without * dot(c, *without) : c;
        };
        for (const std::uint32_t* n = begin; n != end; ++n) mean += colour(*n);
        mean = mean / static_cast<double>(end - begin);
        for (const std::uint32_t* n = begin; n != end; ++n) {
            const Vec3 d = colour(*n) - mean;
            for (std::size_t i = 0; i < 3; ++i)
                for (std::size_t j = 0; j < 3; ++j) m[i][j] += d[static_cast<int>(i)] * d[static_cast<int>(j)];
        }
        Vec3 a = symmetric_eigen(m).vectors[0];
        if (without) a = normalized(a - *without * dot(a, *without), {0, 1, 0});
        return a.x + a.y + a.z < 0 ? -a : a;   // from dark to light
    };
    // sorts the nodes into the pieces between the cuts
    const auto sort = [&](std::uint32_t* begin, std::uint32_t* end, const std::vector<double>& cuts) {
        std::vector<std::vector<std::uint32_t>> pieces(cuts.size() + 1);
        for (const std::uint32_t* n = begin; n != end; ++n) pieces[static_cast<std::size_t>(std::upper_bound(cuts.begin(), cuts.end(), static_cast<double>(value_[*n])) - cuts.begin())].push_back(*n);
        std::uint32_t* at = begin;
        for (const auto& p : pieces) at = std::copy(p.begin(), p.end(), at);
        return pieces;
    };
    Band band;
    band.code = code;
    band.axis = axis_of(nodes.data(), nodes.data() + nodes.size(), nullptr);
    for (const std::uint32_t n : nodes) value_[n] = static_cast<float>(part(colours[n], band.axis));
    const std::vector<double> cuts = levels(nodes.data(), nodes.data() + nodes.size(), kStep, kThinnest);
    std::size_t begin = 0;
    const auto pieces = sort(nodes.data(), nodes.data() + nodes.size(), cuts);
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        if (pieces[i].empty()) continue;
        band.first = static_cast<int>(i);
        band.low = i ? cuts[i - 1] : -1e300;
        std::uint32_t *b = nodes.data() + begin, *e = b + pieces[i].size();
        begin += pieces[i].size();
        band.second_axis = axis_of(b, e, &band.axis);
        for (const std::uint32_t* n = b; n != e; ++n) value_[*n] = static_cast<float>(part(colours[*n], band.second_axis));
        const std::vector<double> across = levels(b, e, 1.4 * kStep, 2.5 * kThinnest);
        const auto parts = sort(b, e, across);
        for (std::size_t j = 0; j < parts.size(); ++j) {
            if (parts[j].empty()) continue;
            band.second = static_cast<int>(j);
            band.second_low = j ? across[j - 1] : -1e300;
            band.begin = order.size();
            double sum[3] = {0, 0, 0};
            for (const std::uint32_t n : parts[j]) {
                order.push_back(n);
                labels_[n] = static_cast<std::int32_t>(bands.size());
                for (std::size_t c = 0; c < 3; ++c) sum[c] += static_cast<double>(colours[n][c]);
            }
            band.end = order.size();
            for (std::size_t c = 0; c < 3; ++c) band.colour[c] = static_cast<float>(sum[c] / static_cast<double>(parts[j].size()));
            bands.push_back(band);
        }
    }
}

// Where the colour changes fast, as at the rim of a glass, the grid sees crumbs of many bands: each goes to the neighbour in its
// region whose colour is most like its own.
void Mosaic::sweep_up(const std::vector<Band>& bands) {
    const std::size_t columns = static_cast<std::size_t>(columns_);
    std::vector<std::uint8_t> seen(size(), 0);
    std::vector<std::uint32_t> piece;
    const auto neighbours = [&](std::size_t n, auto&& body) {
        const std::size_t i = n % columns;
        if (i > 0) body(n - 1);
        if (i + 1 < columns) body(n + 1);
        if (n >= columns) body(n - columns);
        if (n + columns < size()) body(n + columns);
    };
    for (std::size_t start = 0; start < size(); ++start) {
        if (seen[start] || labels_[start] < 0) continue;
        const std::int32_t label = labels_[start];
        piece.assign(1, static_cast<std::uint32_t>(start));
        seen[start] = 1;
        std::int32_t best = -1;
        double least = 1e300;
        const Band& own = bands[static_cast<std::size_t>(label)];
        for (std::size_t k = 0; k < piece.size(); ++k)
            neighbours(piece[k], [&](std::size_t m) {
                const std::int32_t other = labels_[m];
                if (other == label) {
                    if (!seen[m]) {
                        seen[m] = 1;
                        piece.push_back(static_cast<std::uint32_t>(m));
                    }
                } else if (other >= 0 && piece.size() < kCrumb && codes[m] == codes[start]) {
                    const Tint &a = own.colour, &b = bands[static_cast<std::size_t>(other)].colour;
                    double d = 0;
                    for (std::size_t c = 0; c < 3; ++c) d += static_cast<double>((a[c] - b[c]) * (a[c] - b[c]));
                    if (d < least) {
                        least = d;
                        best = other;
                    }
                }
            });
        if (piece.size() < kCrumb && best >= 0)
            for (const std::uint32_t n : piece) labels_[n] = best;
    }
}

void Mosaic::list_nodes(std::vector<Band>& bands, std::vector<std::uint32_t>& order) const {
    std::vector<std::size_t> count(bands.size() + 1, 0);
    for (const std::int32_t l : labels_)
        if (l >= 0) ++count[static_cast<std::size_t>(l) + 1];
    for (std::size_t k = 1; k < count.size(); ++k) count[k] += count[k - 1];
    for (std::size_t k = 0; k < bands.size(); ++k) {
        bands[k].begin = count[k];
        bands[k].end = count[k + 1];
    }
    order.resize(count.back());
    for (std::size_t n = 0; n < size(); ++n)
        if (labels_[n] >= 0) order[count[static_cast<std::size_t>(labels_[n])]++] = static_cast<std::uint32_t>(n);
}

std::vector<Shape> Mosaic::paint(const std::vector<Group>& groups, const std::vector<Tint>& colours, bool beyond) {
    labels_.assign(size(), -1);
    value_.assign(size(), 0);
    member_.assign(size(), 0);
    round_ = 0;
    std::map<Index, std::vector<std::uint32_t>> regions;
    for (std::size_t n = 0; n < size(); ++n)
        if (codes[n]) regions[codes[n]].push_back(static_cast<std::uint32_t>(n));
    std::vector<Band> bands;
    std::vector<std::uint32_t> order;
    std::vector<std::size_t> last;   // of every group
    for (const Group& g : groups) {
        check(task_);
        for (const Index code : g.second) cut(regions[code], code, colours, bands, order);
        last.push_back(bands.size());
    }
    for (int round = 0; round < 2; ++round) sweep_up(bands);
    if (beyond) {   // the bands at the edge go on where there is nothing
        const std::size_t columns = static_cast<std::size_t>(columns_);
        for (int ring = 0; ring < kUnder; ++ring) {
            std::vector<std::pair<std::size_t, std::int32_t>> more;
            for (std::size_t j = 0; j < static_cast<std::size_t>(rows_); ++j)
                for (std::size_t i = 0; i < columns; ++i) {
                    const std::size_t n = j * columns + i;
                    if (labels_[n] >= 0) continue;
                    if (i > 0 && labels_[n - 1] >= 0) more.emplace_back(n, labels_[n - 1]);
                    else if (i + 1 < columns && labels_[n + 1] >= 0) more.emplace_back(n, labels_[n + 1]);
                    else if (j > 0 && labels_[n - columns] >= 0) more.emplace_back(n, labels_[n - columns]);
                    else if (n + columns < size() && labels_[n + columns] >= 0) more.emplace_back(n, labels_[n + columns]);
                }
            for (const auto& [n, l] : more) labels_[n] = l;
        }
    }
    list_nodes(bands, order);
    std::vector<Path> paths(bands.size());
    parallel_for(bands.size(), 8, [&](std::size_t b, std::size_t e) {
        check(task_);
        for (std::size_t k = b; k < e; ++k) paths[k] = outline(static_cast<int>(k), bands, order, colours, beyond);
    });
    std::vector<Shape> shapes;
    std::size_t k = 0;
    for (std::size_t g = 0; g < groups.size(); ++g) {
        Shape group;
        group.text = groups[g].first;
        const bool named = !group.text.empty() && last[g] > k;
        group.kind = Shape::Kind::group;
        if (named) shapes.push_back(group);
        for (; k < last[g]; ++k) {
            if (paths[k].empty()) continue;
            Shape s;
            s.path = std::move(paths[k]);
            s.colour = {bands[k].colour[0], bands[k].colour[1], bands[k].colour[2]};
            shapes.push_back(std::move(s));
        }
        group.kind = Shape::Kind::end;
        if (named) shapes.push_back(group);
    }
    return shapes;
}

std::vector<Mosaic::Border> Mosaic::borders(const std::vector<Index>& keys, const std::function<bool(std::size_t, std::size_t)>& drawn) const {
    const std::size_t columns = static_cast<std::size_t>(columns_);
    std::vector<Point> points;
    std::vector<std::uint32_t> inside;
    std::vector<std::array<std::uint32_t, 2>> pieces;
    // the point on the edge between two nodes belongs to the thing in front
    std::vector<std::int64_t> number(2 * size(), -1);
    const auto point = [&](std::size_t n, bool down) -> std::int64_t {
        const std::size_t m = down ? n + columns : n + 1, edge = 2 * n + down;
        if (number[edge] >= 0) return number[edge];
        const bool first = keys[n] && drawn(n, m), second = keys[m] && drawn(m, n);
        if (!first && !second) return -1;
        const double t = static_cast<double>(first ? ends_[edge] : begins_[edge]);
        points.push_back(place(n) + (place(m) - place(n)) * t);
        inside.push_back(static_cast<std::uint32_t>(first ? n : m));
        return number[edge] = static_cast<std::int64_t>(points.size()) - 1;
    };
    for (std::size_t j = 0; j + 1 < static_cast<std::size_t>(rows_); ++j)
        for (std::size_t i = 0; i + 1 < columns; ++i) {
            const std::size_t a = j * columns + i, b = a + 1, c = a + columns + 1, d = a + columns;
            std::int64_t crossed[4];
            int count = 0;
            if (keys[a] != keys[b]) crossed[count++] = point(a, false);
            if (keys[b] != keys[c]) crossed[count++] = point(b, true);
            if (keys[d] != keys[c]) crossed[count++] = point(d, false);
            if (keys[a] != keys[d]) crossed[count++] = point(a, true);
            if (count == 2 && crossed[0] >= 0 && crossed[1] >= 0) pieces.push_back({static_cast<std::uint32_t>(crossed[0]), static_cast<std::uint32_t>(crossed[1])});
            else if (count > 2)   // three things meet: the lines end near each other, and their round ends close the gap
                for (int k = 0; k < count; ++k)
                    for (int l = k + 1; l < count; ++l)
                        if (crossed[k] >= 0 && crossed[l] >= 0 && keys[inside[static_cast<std::size_t>(crossed[k])]] == keys[inside[static_cast<std::size_t>(crossed[l])]])
                            pieces.push_back({static_cast<std::uint32_t>(crossed[k]), static_cast<std::uint32_t>(crossed[l])});
        }
    std::vector<Border> out;
    for (const std::vector<std::uint32_t>& line : join(pieces, points.size())) {
        if (line.size() < 4) continue;
        Border b;
        for (const std::uint32_t k : line) {
            b.points.push_back(points[k]);
            b.nodes.push_back(inside[k]);
        }
        out.push_back(std::move(b));
    }
    return out;
}

// The outline of a band with what it reaches under later ones
Path Mosaic::outline(int label, const std::vector<Band>& bands, const std::vector<std::uint32_t>& order, const std::vector<Tint>& colours, bool beyond) {
    const Band& band = bands[static_cast<std::size_t>(label)];
    if (band.begin == band.end) return {};
    const int nx = columns_, ny = rows_;
    // the part of the grid with the band in it
    int x0 = nx, x1 = -1, y0 = ny, y1 = -1;
    for (std::size_t k = band.begin; k < band.end; ++k) {
        const int i = static_cast<int>(order[k]) % nx, j = static_cast<int>(order[k]) / nx;
        x0 = std::min(x0, i);
        x1 = std::max(x1, i);
        y0 = std::min(y0, j);
        y1 = std::max(y1, j);
    }
    // one step around the grid belongs to it here: everything ends there
    x0 = std::max(-1, x0 - kUnder - 1);
    y0 = std::max(-1, y0 - kUnder - 1);
    x1 = std::min(nx, x1 + kUnder + 1);
    y1 = std::min(ny, y1 + kUnder + 1);
    const int wide = x1 - x0 + 1, high = y1 - y0 + 1;
    const auto local = [&](int i, int j) { return static_cast<std::size_t>(j - y0) * static_cast<std::size_t>(wide) + static_cast<std::size_t>(i - x0); };
    const auto node = [&](int i, int j) { return static_cast<std::size_t>(j) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(i); };
    std::vector<std::uint8_t> in(static_cast<std::size_t>(wide) * static_cast<std::size_t>(high), 0);   // 1: of the band, 2 ...: so many steps under later ones
    std::vector<std::pair<int, int>> front, next;
    for (std::size_t k = band.begin; k < band.end; ++k) {
        const int i = static_cast<int>(order[k]) % nx, j = static_cast<int>(order[k]) / nx;
        in[local(i, j)] = 1;
        front.emplace_back(i, j);
    }
    for (int ring = 0; ring < kUnder; ++ring) {
        next.clear();
        for (const auto& [i, j] : front)
            for (int dj = -1; dj <= 1; ++dj)
                for (int di = -1; di <= 1; ++di) {
                    const int p = i + di, q = j + dj;
                    if (p < 0 || p >= nx || q < 0 || q >= ny || in[local(p, q)] || labels_[node(p, q)] <= label) continue;
                    in[local(p, q)] = static_cast<std::uint8_t>(ring + 2);
                    next.emplace_back(p, q);
                }
        std::swap(front, next);
    }

    // where the outline crosses the edge from the node p, which is inside, to q
    const auto crossing = [&](int pi, int pj, int qi, int qj) -> Knot {
        if (qi < 0 || qi >= nx || qj < 0 || qj >= ny) return {{left_ + step_ * 0.5 * (pi + qi), top_ + step_ * 0.5 * (pj + qj)}, Kind::hidden};
        const std::size_t p = node(pi, pj), q = node(qi, qj);
        const bool down = pi == qi, ahead = down ? qj > pj : qi > pi;
        const std::size_t edge = 2 * std::min(p, q) + (down ? 1 : 0);
        const std::int32_t of_p = labels_[p], of_q = labels_[q];
        const Point a = place(p), d = place(q) - a;
        const std::uint8_t ring = in[local(pi, pj)];
        if (of_q > label) return {a + d * 0.5, Kind::hidden};   // far enough under later ones
        // the region that p belongs to ends before q
        const bool real = codes[p] && codes[q] != codes[p];
        if (real && !(beyond && !codes[q])) {
            const double t = ahead ? static_cast<double>(ends_[edge]) : 1 - static_cast<double>(begins_[edge]);
            // under another region: not quite to its edge, except where the outline goes on from the band's own
            const bool own = ring == 1 || codes[p] == band.code || ring == 2;
            return {a + d * (own ? t : 0.5 * t), own ? Kind::edge : Kind::hidden};
        }
        if (!codes[p] || !codes[q] || of_q < 0) return {a + d * 0.5, Kind::hidden};
        // between two bands of a region: where the colour passes the limit of the later one
        const Band &later = bands[static_cast<std::size_t>(of_p)], &earlier = bands[static_cast<std::size_t>(of_q)];
        const bool first = later.first != earlier.first;
        const Vec3& axis = first ? later.axis : later.second_axis;
        const double limit = first ? later.low : later.second_low, u = part(colours[p], axis), v = part(colours[q], axis);
        const double t = std::fabs(u - v) > 1e-12 ? clamp((u - limit) / (u - v), 0.02, 0.98) : 0.5;
        return {a + d * (ring == 1 ? t : 0.5 * t), ring == 1 ? Kind::level : Kind::hidden};
    };

    // ---- the outline cell by cell: from the edge where a walk around the cell leaves the area to the one where it entered
    struct Link {
        std::int32_t next = -1;
    };
    std::vector<Link> links(2 * in.size());
    std::vector<std::size_t> starts;
    const auto edge_of = [&](int i, int j, int side) {   // of the cell at (i, j): above, right, below, left
        return side == 0 ? 2 * local(i, j) : (side == 1 ? 2 * local(i + 1, j) + 1 : (side == 2 ? 2 * local(i, j + 1) : 2 * local(i, j) + 1));
    };
    for (int j = y0; j < y1; ++j)
        for (int i = x0; i < x1; ++i) {
            const bool c[4] = {in[local(i, j)] != 0, in[local(i + 1, j)] != 0, in[local(i + 1, j + 1)] != 0, in[local(i, j + 1)] != 0};
            const int count = c[0] + c[1] + c[2] + c[3];
            if (count == 0 || count == 4) continue;
            for (int s = 0; s < 4; ++s) {
                if (c[s] || !c[(s + 1) % 4]) continue;
                int e = s + 1;
                while (c[(e + 1) % 4]) ++e;
                const std::size_t from = edge_of(i, j, e % 4), to = edge_of(i, j, s);
                links[from].next = static_cast<std::int32_t>(to);
                starts.push_back(from);
            }
        }
    Path path;
    std::vector<Knot> loop;
    for (const std::size_t start : starts) {
        if (links[start].next < 0) continue;
        loop.clear();
        for (std::size_t e = start; links[e].next >= 0;) {
            const int i = static_cast<int>(e / 2 % static_cast<std::size_t>(wide)) + x0, j = static_cast<int>(e / 2 / static_cast<std::size_t>(wide)) + y0;
            const int k = e % 2 ? i : i + 1, l = e % 2 ? j + 1 : j;
            loop.push_back(in[local(i, j)] ? crossing(i, j, k, l) : crossing(k, l, i, j));
            const std::size_t n = static_cast<std::size_t>(links[e].next);
            links[e].next = -1;
            e = n;
        }
        smooth(loop, path);
    }
    return path;
}

// The points of a line that is not seen, as few as describe it roughly (Douglas and Peucker)
void few_lines(const std::vector<Point>& p, std::size_t first, std::size_t last, double tolerance, Path& path) {
    const Point a = p[first], d = p[last] - a;
    const double l = length(d);
    std::size_t worst = first;
    double most = tolerance;
    for (std::size_t k = first + 1; k < last; ++k) {
        const Point q = p[k] - a;
        const double off = l > 1e-9 ? std::fabs(cross(d, q)) / l : length(q);
        if (off > most) {
            most = off;
            worst = k;
        }
    }
    if (worst == first) {
        path.line(p[last]);
        return;
    }
    few_lines(p, first, worst, tolerance, path);
    few_lines(p, worst, last, tolerance, path);
}

// A loop of points as curves: exact where the edges of things are, looser between bands, rough where nothing is seen of it
void Mosaic::smooth(std::vector<Knot>& loop, Path& path) const {
    if (loop.size() < 3) return;
    double area = 0;
    for (std::size_t k = 0; k < loop.size(); ++k) area += cross(loop[k].p, loop[(k + 1) % loop.size()].p);
    if (std::fabs(area) < 0.1 * step_ * step_) return;
    const std::size_t n = loop.size();
    const auto knot = [&](std::size_t k) -> const Knot& { return loop[k % n]; };
    // corners: where the kind changes, and at the edges of things where the direction does within about a step of the grid
    std::vector<std::size_t> corners;
    for (std::size_t k = 0; k < n; ++k) {
        const Knot &a = knot(k + n - 1), &b = knot(k), &c = knot(k + 1);
        bool corner = a.kind != b.kind || c.kind != b.kind;
        if (!corner && b.kind == Kind::edge) {
            const Point u = b.p - knot(k + n - 2).p, v = knot(k + 2).p - b.p;
            corner = std::fabs(std::atan2(cross(u, v), dot(u, v))) > 0.9;
        }
        if (corner) corners.push_back(k);
    }
    const auto draw = [&](std::vector<Point>& p, Kind kind, bool closed) {
        if (kind == Kind::hidden) {
            if (closed) p.push_back(p.front());
            few_lines(p, 0, p.size() - 1, 1.2 * step_, path);
            return;
        }
        if (kind == Kind::level && p.size() > 3) {   // without the noise of the grid
            for (int round = 0; round < 2; ++round) {
                Point before = closed ? p.back() : p[0];
                for (std::size_t k = closed ? 0 : 1; k + (closed ? 0 : 1) < p.size(); ++k) {
                    const Point now = p[k];
                    p[k] = (before + now * 2 + p[(k + 1) % p.size()]) * 0.25;
                    before = now;
                }
            }
            if (path.steps.back() == 'M') path.points.back() = p[0];
        }
        fit_curves(p, (kind == Kind::edge ? 0.06 : 0.3) * step_, closed, path);
    };
    std::vector<Point> p;
    path.move(knot(corners.empty() ? 0 : corners[0]).p);
    if (corners.empty()) {
        for (const Knot& k : loop) p.push_back(k.p);
        draw(p, loop[0].kind, true);
    }
    for (std::size_t c = 0; c < corners.size(); ++c) {
        const std::size_t first = corners[c], last = c + 1 < corners.size() ? corners[c + 1] : corners[0] + n;
        p.clear();
        for (std::size_t k = first; k <= last; ++k) p.push_back(knot(k).p);
        draw(p, knot(first).kind, false);
    }
    path.close();
}

std::string id_of(const std::string& s) {   // letters, digits and hyphens
    std::string out;
    for (const char c : s) out += (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ? c : '-';
    return out;
}

}  // namespace

Drawing draw_scene(const Scene& scene, const Task* task, double nodes) {
    Drawing d;
    d.width = scene.view.width;
    d.height = scene.view.height;
    d.title = scene.title;
    const Tracer tracer(scene, Tracer::Purpose::drawing);
    const auto tint = [](const Rgb& c) {
        const auto s = [](double x) { return static_cast<float>(srgb_from_light(clamp(x, 0, 1))); };
        return Tint{s(c.r), s(c.g), s(c.b)};
    };
    if (!scene.transparent) {
        Shape s;
        s.kind = Shape::Kind::gradient;
        const auto colour = [&](double y) {
            const Tint t = tint(tracer.background(y));
            return Colour{t[0], t[1], t[2]};
        };
        const bool plain = colour(0) == colour(d.height);
        for (int k = 0; k <= (plain ? 0 : 32); ++k) s.colours.push_back(colour(d.height * k / 32));
        d.shapes.push_back(std::move(s));
    }

    // ---- the picture on a grid: the translucent things alone, and the solid ones as they are seen through those before them
    report(task, 0.02);
    const auto look = [&](bool solid) {
        return [&tracer, solid](double x, double y) {
            thread_local Sight s;
            tracer.look(x, y, s);
            return code_of(s, solid);
        };
    };
    Mosaic veils(d.width, d.height, nodes, look(false), task), solids(d.width, d.height, nodes, look(true), task);
    std::vector<Tint> opacity(veils.size());
    std::vector<float> depth(solids.size(), 0), tags(solids.size(), 0);
    std::vector<std::int32_t> parts(solids.size(), -1);
    const std::size_t columns = static_cast<std::size_t>(veils.columns());
    parallel_for(static_cast<std::size_t>(veils.rows()), 4, [&](std::size_t b, std::size_t e) {
        Sight s;
        for (std::size_t j = b; j < e; ++j) {
            check(task);
            for (std::size_t i = 0; i < columns; ++i) {
                const std::size_t n = j * columns + i;
                const double x = veils.x(i), y = veils.y(j);
                tracer.look(x, y, s);
                const auto through = [&](Rgb light, double alpha, double limit) {
                    for (std::size_t k = s.veils.size(); k-- > 0;) {
                        const Veil& v = s.veils[k];
                        if (v.depth >= limit) continue;
                        light = v.light + light * (1 - v.alpha);
                        alpha = v.alpha + alpha * (1 - v.alpha);
                    }
                    return std::pair{light * (1 / std::max(alpha, 1e-9)), alpha};
                };
                if (!s.veils.empty()) {
                    const auto [light, alpha] = scene.transparent ? through({}, 0, 1e300) : through(tracer.background(y), 1, 1e300);
                    veils.codes[n] = code_of(s, false);
                    veils.colours[n] = tint(light);
                    opacity[n].fill(static_cast<float>(alpha));
                }
                if (s.solid.part >= 0) {
                    solids.codes[n] = code_of(s, true);
                    solids.colours[n] = tint(through(tracer.shade(s.solid, 1, 1, y), 1, s.solid.depth).first);
                    depth[n] = static_cast<float>(s.solid.depth);
                    parts[n] = s.solid.part;
                    tags[n] = static_cast<float>(s.solid.tag);
                }
            }
        }
    });

    // ---- the translucent things
    report(task, 0.3);
    const auto regions_of = [](const std::vector<Index>& codes) {
        std::vector<Index> list(codes);
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
        if (!list.empty() && list[0] == 0) list.erase(list.begin());
        return list;
    };
    const std::vector<Index> clear = regions_of(veils.codes);
    if (!clear.empty()) {
        veils.find_edges();
        Shape group;
        group.kind = Shape::Kind::group;
        group.text = "surface";
        if (scene.transparent) {
            group.mask = static_cast<int>(d.masks.size());
            d.masks.push_back(veils.paint({{"", clear}}, opacity, false));
        }
        d.shapes.push_back(group);
        for (Shape& s : veils.paint({{"", clear}}, veils.colours, scene.transparent)) d.shapes.push_back(std::move(s));
        group.kind = Shape::Kind::end;
        d.shapes.push_back(group);
    }

    // ---- the solid ones, from the farthest to the nearest, every atom and bond as a group with its name
    report(task, 0.6);
    solids.find_edges();
    struct Object {
        std::string name;
        double depth = 0;
        std::size_t nodes = 0;
        std::vector<Index> codes;
    };
    const auto name_of = [&](int part) -> std::string {
        const int spheres = static_cast<int>(scene.spheres.size()), bars = static_cast<int>(scene.bars.size());
        if (part < spheres) return "atom-" + id_of(scene.atom_names[static_cast<std::size_t>(scene.sphere_atoms[static_cast<std::size_t>(part)])]);
        if (part < tracer.bar_part(bars)) {
            const int bond = scene.bar_bonds[static_cast<std::size_t>((part - spheres) / 4)];
            if (bond == -1) return "measurement";
            if (bond == -2) return "arrows";
            const Bond& b = scene.bonds[static_cast<std::size_t>(bond)];
            return "bond-" + id_of(scene.atom_names[static_cast<std::size_t>(b.a)]) + "-" + id_of(scene.atom_names[static_cast<std::size_t>(b.b)]);
        }
        return part < tracer.surface_part(0) ? "arrows" : "surface-" + std::to_string((part - tracer.surface_part(0)) / 16 + 1);
    };
    std::map<std::string, Object> objects;
    std::map<Index, std::string> known;
    for (std::size_t n = 0; n < solids.size(); ++n) {
        const Index code = solids.codes[n];
        if (!code) continue;
        auto it = known.find(code);
        if (it == known.end()) {
            it = known.emplace(code, name_of(parts[n])).first;
            objects[it->second].codes.push_back(code);
        }
        Object& o = objects[it->second];
        o.depth += static_cast<double>(depth[n]);
        ++o.nodes;
    }
    std::vector<Object> sorted;
    for (auto& [name, o] : objects) {
        o.name = name;
        o.depth /= static_cast<double>(o.nodes);
        sorted.push_back(std::move(o));
    }
    std::sort(sorted.begin(), sorted.end(), [](const Object& a, const Object& b) { return a.depth > b.depth; });
    std::vector<Mosaic::Group> groups;
    for (const Object& o : sorted) groups.emplace_back(o.name, o.codes);
    for (Shape& s : solids.paint(groups, solids.colours, false)) d.shapes.push_back(std::move(s));

    // ---- lines
    report(task, 0.9);
    const auto group = [&](const char* name, std::vector<Shape> shapes) {
        if (shapes.empty()) return;
        Shape g;
        g.kind = Shape::Kind::group;
        g.text = name;
        d.shapes.push_back(g);
        for (Shape& s : shapes) d.shapes.push_back(std::move(s));
        g.kind = Shape::Kind::end;
        d.shapes.push_back(g);
    };
    if (scene.style.outlines) {
        // around every thing, where it is in front of another or of nothing (shade_fragment in shaders.h)
        std::vector<Index> keys(solids.size(), 0);
        for (std::size_t n = 0; n < keys.size(); ++n)
            if (parts[n] >= 0) keys[n] = parts[n] >= tracer.surface_part(0) ? mixed(7, parts[n]) : mixed(11, static_cast<int>(tags[n]));
        std::vector<Shape> lines;
        for (const Mosaic::Border& b : solids.borders(keys, [&](std::size_t in, std::size_t out) {
                 return !keys[out] || depth[out] - depth[in] > 0.35f || (std::fabs(tags[out] - tags[in]) > 0.5f && depth[out] > depth[in] - 0.05f);
             })) {
            Shape s;
            s.kind = Shape::Kind::line;
            s.width = 0.9;
            Rgb sum;
            Sight sight;
            for (const std::uint32_t n : b.nodes) {
                const double x = solids.x(n % columns), y = solids.y(n / columns);
                tracer.look(x, y, sight);
                Rgb light = tracer.shade(sight.solid, 1, 1, y, 0.08);
                for (std::size_t v = sight.veils.size(); v-- > 0;)
                    if (sight.veils[v].depth < sight.solid.depth) light = sight.veils[v].light + light * (1 - sight.veils[v].alpha);
                sum = sum + light;
            }
            const Tint t = tint(sum * (1.0 / static_cast<double>(b.nodes.size())));
            s.colour = {t[0], t[1], t[2]};
            s.path.move(b.points[0]);
            fit_curves(b.points, 0.1 * solids.step(), false, s.path);
            lines.push_back(std::move(s));
        }
        group("outlines", std::move(lines));
    }
    group("mesh", mesh_lines(scene, tracer, task));
    group("contours", slice_lines(scene, tracer, task));
    add_overlay(d, scene);
    return d;
}

}  // namespace psiview
