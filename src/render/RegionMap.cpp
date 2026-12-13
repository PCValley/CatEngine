#include "render/RegionMap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <stdexcept>

namespace pv {

namespace {

constexpr size_t kMaxRegions = 65535;
constexpr int kMaxBorderWidth = 32;

std::string idOf(Color c) {
    char text[8];
    std::snprintf(text, sizeof text, "%06x", static_cast<unsigned>(c & 0x00FFFFFFu));
    return text;
}

// `top` over `under`, where both can be see-through.
Color over(Color top, Color under) {
    const uint32_t ta = top >> 24;
    const uint32_t ua = under >> 24;
    if (ta == 255 || ua == 0) return top;
    if (ta == 0) return under;
    const uint32_t keep = ua * (255 - ta) / 255;
    const uint32_t a = ta + keep;
    auto channel = [&](int shift) {
        return static_cast<uint8_t>((((top >> shift) & 0xFF) * ta + ((under >> shift) & 0xFF) * keep) / a);
    };
    return rgba(channel(16), channel(8), channel(0), static_cast<uint8_t>(a));
}

std::pair<int, int> ordered(int a, int b) {
    return {std::min(a, b), std::max(a, b)};
}

}  // namespace

RegionMap::RegionMap(const Sprite& picture) : width_(picture.w), height_(picture.h) {
    regions_.emplace_back();  // number 0: no region
    cells_.resize(picture.pixels.size(), 0);

    std::unordered_map<Color, int> byColor;
    std::vector<double> sumX(1, 0), sumY(1, 0);
    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            const size_t at = static_cast<size_t>(y) * width_ + x;
            if ((picture.pixels[at] >> 24) < 128) continue;
            const Color c = picture.pixels[at] | 0xFF000000u;
            auto [it, added] = byColor.try_emplace(c, static_cast<int>(regions_.size()));
            if (added) {
                if (regions_.size() > kMaxRegions) {
                    throw std::runtime_error("the map has over 65535 colours: paint each region in one flat colour, "
                                             "without smoothing");
                }
                Region r;
                r.id = idOf(c);
                r.original = r.color = c;
                byId_[r.id] = it->second;
                regions_.push_back(std::move(r));
                sumX.push_back(0);
                sumY.push_back(0);
            }
            const int index = it->second;
            cells_[at] = static_cast<uint16_t>(index);
            ++regions_[static_cast<size_t>(index)].size;
            sumX[static_cast<size_t>(index)] += x;
            sumY[static_cast<size_t>(index)] += y;
        }
    }
    if (count() == 0) throw std::runtime_error("the map has no regions: every pixel is see-through");

    // The label place is the region's own pixel closest to its average position, which can lie outside a curved
    // region. The same pass finds which regions touch.
    std::vector<double> best(regions_.size(), std::numeric_limits<double>::max());
    std::set<std::pair<int, int>> touching;
    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            const int here = cells_[static_cast<size_t>(y) * width_ + x];
            if (x + 1 < width_) {
                const int right = cells_[static_cast<size_t>(y) * width_ + x + 1];
                if (right != here && right && here) touching.insert(ordered(here, right));
            }
            if (y + 1 < height_) {
                const int below = cells_[static_cast<size_t>(y + 1) * width_ + x];
                if (below != here && below && here) touching.insert(ordered(here, below));
            }
            if (here == 0) continue;
            Region& r = regions_[static_cast<size_t>(here)];
            const double dx = x - sumX[static_cast<size_t>(here)] / r.size;
            const double dy = y - sumY[static_cast<size_t>(here)] / r.size;
            const double distance = dx * dx + dy * dy;
            if (distance < best[static_cast<size_t>(here)]) {
                best[static_cast<size_t>(here)] = distance;
                r.x = x;
                r.y = y;
            }
        }
    }
    for (const auto& [a, b] : touching) {
        regions_[static_cast<size_t>(a)].neighbours.push_back(b);
        regions_[static_cast<size_t>(b)].neighbours.push_back(a);
    }
    fit();
}

int RegionMap::find(const std::string& id) const {
    auto it = byId_.find(id);
    return it == byId_.end() ? 0 : it->second;
}

// ---- colours

void RegionMap::setColor(int index, Color c) {
    Region& r = regions_[static_cast<size_t>(index)];
    if (r.color == c) return;
    r.color = c;
    dirty_ = true;
}

void RegionMap::resetColor(int index) {
    setColor(index, regions_[static_cast<size_t>(index)].original);
}

void RegionMap::setBorders(Color c, int width) {
    width = std::clamp(width, 0, kMaxBorderWidth);
    if (borderColor_ == c && borderWidth_ == width) return;
    borderColor_ = c;
    borderWidth_ = width;
    dirty_ = true;
}

void RegionMap::setBorder(int a, int b, Color c) {
    auto [it, added] = borders_.try_emplace(ordered(a, b), c);
    if (!added && it->second == c) return;
    it->second = c;
    dirty_ = true;
}

void RegionMap::resetBorder(int a, int b) {
    if (borders_.erase(ordered(a, b)) > 0) dirty_ = true;
}

void RegionMap::setOutline(int index, Color c) {
    Region& r = regions_[static_cast<size_t>(index)];
    if (r.outlined && r.outline == c) return;
    r.outlined = true;
    r.outline = c;
    dirty_ = true;
}

void RegionMap::resetOutline(int index) {
    Region& r = regions_[static_cast<size_t>(index)];
    if (!r.outlined) return;
    r.outlined = false;
    dirty_ = true;
}

Color RegionMap::borderColor(int here, int there) const {
    const Region& a = regions_[static_cast<size_t>(here)];
    const Region& b = regions_[static_cast<size_t>(there)];
    if (a.outlined) return a.outline;
    if (b.outlined) return b.outline;
    if (!borders_.empty()) {
        auto it = borders_.find(ordered(here, there));
        if (it != borders_.end()) return it->second;
    }
    return borderColor_;
}

// ---- view

double RegionMap::fitZoom() const {
    return std::min(static_cast<double>(viewW_) / width_, static_cast<double>(viewH_) / height_);
}

// Keeps the zoom between "the whole map" and kMaxZoom, and the map inside the view.
void RegionMap::clampView() {
    const double smallest = fitZoom();
    if (fitted_) zoom_ = smallest;
    zoom_ = std::clamp(zoom_, smallest, std::max(smallest, kMaxZoom));
    auto clampAxis = [this](double& middle, double mapSize, double viewSize) {
        const double half = viewSize / 2.0 / zoom_;
        middle = half * 2.0 >= mapSize ? mapSize / 2.0 : std::clamp(middle, half, mapSize - half);
    };
    clampAxis(centerX_, width_, viewW_);
    clampAxis(centerY_, height_, viewH_);
    dirty_ = true;
}

void RegionMap::setView(int x, int y, int w, int h) {
    w = std::max(1, w);
    h = std::max(1, h);
    const bool resized = w != viewW_ || h != viewH_;
    // Moving the view only moves the finished picture.
    viewX_ = x;
    viewY_ = y;
    if (!resized) return;
    viewW_ = w;
    viewH_ = h;
    clampView();
}

void RegionMap::fit() {
    fitted_ = true;
    clampView();
}

void RegionMap::pan(double dx, double dy) {
    if (dx == 0 && dy == 0) return;
    centerX_ -= dx / zoom_;
    centerY_ -= dy / zoom_;
    clampView();
}

void RegionMap::setZoom(double zoom) {
    fitted_ = false;
    zoom_ = zoom;
    clampView();
}

void RegionMap::zoomBy(double factor, double sx, double sy) {
    if (!(factor > 0) || factor == 1) return;
    const double fromMiddleX = sx - viewMiddleX();
    const double fromMiddleY = sy - viewMiddleY();
    const double mx = centerX_ + fromMiddleX / zoom_;
    const double my = centerY_ + fromMiddleY / zoom_;
    const double smallest = fitZoom();
    fitted_ = false;
    zoom_ = std::clamp(zoom_ * factor, smallest, std::max(smallest, kMaxZoom));
    centerX_ = mx - fromMiddleX / zoom_;
    centerY_ = my - fromMiddleY / zoom_;
    // Zoomed all the way out is the same as fitted, so it follows the window again.
    if (zoom_ == smallest) fitted_ = true;
    clampView();
}

void RegionMap::center(double mx, double my) {
    centerX_ = mx;
    centerY_ = my;
    clampView();
}

void RegionMap::toScreen(double mx, double my, double& sx, double& sy) const {
    sx = viewMiddleX() + (mx - centerX_) * zoom_;
    sy = viewMiddleY() + (my - centerY_) * zoom_;
}

// Screen pixels are looked up by their middle, hence the half.
int RegionMap::mapColumn(int sx) const {
    return static_cast<int>(std::floor(centerX_ + (sx + 0.5 - viewMiddleX()) / zoom_));
}

int RegionMap::mapRow(int sy) const {
    return static_cast<int>(std::floor(centerY_ + (sy + 0.5 - viewMiddleY()) / zoom_));
}

// ---- what is at a screen point

int RegionMap::sample(int sx, int sy) const {
    const int mx = mapColumn(sx);
    const int my = mapRow(sy);
    if (mx < 0 || my < 0 || mx >= width_ || my >= height_) return 0;
    return cells_[static_cast<size_t>(my) * width_ + mx];
}

int RegionMap::regionAt(int sx, int sy) const {
    if (sx < viewX_ || sy < viewY_ || sx >= viewX_ + viewW_ || sy >= viewY_ + viewH_) return 0;
    return sample(sx, sy);
}

bool RegionMap::borderAt(int sx, int sy, int reach, int& a, int& b) const {
    if (sx < viewX_ || sy < viewY_ || sx >= viewX_ + viewW_ || sy >= viewY_ + viewH_) return false;
    const int here = sample(sx, sy);
    int closest = reach * reach + 1;
    int other = here;
    for (int dy = -reach; dy <= reach; ++dy) {
        for (int dx = -reach; dx <= reach; ++dx) {
            const int distance = dx * dx + dy * dy;
            if (distance >= closest) continue;
            const int there = sample(sx + dx, sy + dy);
            if (there == here) continue;
            closest = distance;
            other = there;
        }
    }
    if (other == here) return false;
    a = here ? here : other;
    b = here ? other : 0;
    return true;
}

// ---- drawing

void RegionMap::render() {
    // Every screen pixel's region, with a margin so borders at the edge of the view know what lies beyond it.
    const int margin = borderWidth_;
    const int w = viewW_ + margin * 2;
    const int h = viewH_ + margin * 2;
    std::vector<int> columns(static_cast<size_t>(w));
    for (int x = 0; x < w; ++x) columns[static_cast<size_t>(x)] = mapColumn(viewX_ + x - margin);
    std::vector<uint16_t> seen(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        const int my = mapRow(viewY_ + y - margin);
        if (my < 0 || my >= height_) continue;
        const uint16_t* from = &cells_[static_cast<size_t>(my) * width_];
        uint16_t* to = &seen[static_cast<size_t>(y) * w];
        for (int x = 0; x < w; ++x) {
            const int mx = columns[static_cast<size_t>(x)];
            if (mx >= 0 && mx < width_) to[x] = from[mx];
        }
    }

    image_.w = viewW_;
    image_.h = viewH_;
    image_.pixels.assign(static_cast<size_t>(viewW_) * viewH_, 0);
    // A border of width 1 is the pixel before the change, width 2 is one pixel on each side, and so on.
    const int after = borderWidth_ / 2;
    const int before = borderWidth_ - after;
    int lastHere = -1, lastThere = -1;
    Color lastColor = 0;
    for (int y = 0; y < viewH_; ++y) {
        for (int x = 0; x < viewW_; ++x) {
            const uint16_t* at = &seen[static_cast<size_t>(y + margin) * w + x + margin];
            const int here = *at;
            int there = here;
            for (int d = 1; d <= before && there == here; ++d) {
                if (at[d] != here) there = at[d];
                else if (at[static_cast<ptrdiff_t>(d) * w] != here) there = at[static_cast<ptrdiff_t>(d) * w];
                else if (d <= after && at[-d] != here) there = at[-d];
                else if (d <= after && at[-static_cast<ptrdiff_t>(d) * w] != here) there = at[-static_cast<ptrdiff_t>(d) * w];
            }
            Color c = regions_[static_cast<size_t>(here)].color;
            if (there != here) {
                if (here != lastHere || there != lastThere) {
                    lastColor = borderColor(here, there);
                    lastHere = here;
                    lastThere = there;
                }
                c = over(lastColor, c);
            }
            image_.pixels[static_cast<size_t>(y) * viewW_ + x] = c;
        }
    }
    dirty_ = false;
}

void RegionMap::draw(Canvas& canvas) {
    if (dirty_) render();
    canvas.blit(image_, viewX_, viewY_);
}

}  // namespace pv
