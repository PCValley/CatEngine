#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "render/Canvas.h"

namespace pv {

// A map made of regions, such as countries or provinces. It is read from a PNG where every region is painted in
// one flat colour of its own, and see-through pixels belong to no region (the sea, for example). A region's id is
// its colour in that file as six hex digits, such as "c81e1e". Recolouring a region doesn't change its id.
//
// The view is a rectangle on the screen that looks at part of the map. Its zoom is the number of screen pixels
// per map pixel. Borders are drawn with the same width on screen at every zoom.
class RegionMap {
public:
    // Throws std::runtime_error if the picture has no regions, or so many that it can't have flat colours.
    explicit RegionMap(const Sprite& picture);

    struct Region {
        std::string id;
        Color original = 0;           // its colour in the file
        Color color = 0;              // the colour it is drawn in
        bool outlined = false;
        Color outline = 0;
        int x = 0, y = 0;             // a map pixel inside the region, near its middle: a place for a label
        int size = 0;                 // how many map pixels it covers
        std::vector<int> neighbours;  // indexes of the regions it touches
    };

    int width() const { return width_; }
    int height() const { return height_; }
    // Regions are numbered from 1. Number 0 is "no region".
    int count() const { return static_cast<int>(regions_.size()) - 1; }
    const Region& region(int index) const { return regions_[static_cast<size_t>(index)]; }
    // The region with this id, or 0.
    int find(const std::string& id) const;

    // ---- colours
    void setColor(int index, Color c);
    void resetColor(int index);
    // The colour and width, in screen pixels, of every border that has no colour of its own.
    void setBorders(Color c, int width);
    // The border between two regions. 0 for `b` is the border with no region.
    void setBorder(int a, int b, Color c);
    void resetBorder(int a, int b);
    // The whole edge of one region, drawn over the borders. Used to show a selection.
    void setOutline(int index, Color c);
    void resetOutline(int index);

    // ---- view
    void setView(int x, int y, int w, int h);
    void fit();                                     // shows the whole map, and keeps it fitted until it is moved
    void pan(double dx, double dy);                 // in screen pixels: the map follows the mouse
    void zoomBy(double factor, double sx, double sy);  // the map stays still under the screen point (sx, sy)
    void center(double mx, double my);              // in map pixels
    void setZoom(double zoom);
    double zoom() const { return zoom_; }
    double viewMiddleX() const { return viewX_ + viewW_ / 2.0; }
    double viewMiddleY() const { return viewY_ + viewH_ / 2.0; }
    void toScreen(double mx, double my, double& sx, double& sy) const;

    // ---- what is at a screen point
    // The region there, or 0.
    int regionAt(int sx, int sy) const;
    // The closest border within `reach` screen pixels, as the two regions it separates. Returns false if there
    // is none. Either side can be 0, but then it is `b`.
    bool borderAt(int sx, int sy, int reach, int& a, int& b) const;

    void draw(Canvas& canvas);

private:
    static constexpr double kMaxZoom = 64.0;

    double fitZoom() const;
    void clampView();
    int mapColumn(int sx) const;
    int mapRow(int sy) const;
    // The region at a screen point, without checking that the point is inside the view.
    int sample(int sx, int sy) const;
    Color borderColor(int here, int there) const;
    void render();

    int width_ = 0;
    int height_ = 0;
    std::vector<uint16_t> cells_;  // the region of every map pixel
    std::vector<Region> regions_;
    std::unordered_map<std::string, int> byId_;

    Color borderColor_ = rgba(20, 20, 28);
    int borderWidth_ = 1;
    std::map<std::pair<int, int>, Color> borders_;

    int viewX_ = 0, viewY_ = 0, viewW_ = 1, viewH_ = 1;
    double centerX_ = 0, centerY_ = 0;
    double zoom_ = 1;
    bool fitted_ = true;

    // The finished picture. It is only drawn again after something changed.
    Sprite image_;
    bool dirty_ = true;
};

}  // namespace pv
