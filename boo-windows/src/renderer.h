// Port of GhostView.swift's drawing: a 112x100 canvas at one pixel per art pixel.
#pragma once
#include "ghost.h"

class Renderer {
public:
    uint32_t pixels[Canvas::width * Canvas::height] = {};   // premultiplied BGRA, top row first

    struct Area { int left, top, right, bottom; };     // in art pixels, right and bottom not included

    /// Redraws only if the picture could differ from the last one. Says whether any pixel really
    /// changed, and where.
    bool refresh(const Ghost &g, Area &changed);
    void render(const Ghost &g);

private:
    std::vector<int> lastPicture, picture;
    uint32_t before[Canvas::width * Canvas::height] = {};
    void over(int x, int row, uint32_t source);
    void fill(int x, int y, Color c);                  // y from the bottom, like the Mac
    void drawBody(const Ghost &g);
    void drawCobwebs(const Ghost &g);
    void drawParticle(const Particle &p);
};
