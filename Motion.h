#pragma once
#include <cmath>
#include <algorithm>

struct Prefs {
    bool active=true, startup=false, fullscreen=false, glass=true;
    int edge=1, showMs=320, hideMs=320;
};

namespace dock {
struct Area {
    int left, right, bottom, height;
    bool inStrip(int x,int y,int px) const {
        return left<=x && x<right && y>=bottom-px && y<bottom;
    }
    bool wants(int x,int y,bool open,int edge) const {
        return inStrip(x,y,open ? height : edge);
    }
};

// The native taskbar is one DWM surface. Interpolate its physical position,
// never individual icons. Direction changes start from the current position.
struct Motion {
    bool revealed=false, moving=false;
    double from=0, pos=0, since=0, duration=0, lastFrame=0;
    void snap(bool show) {
        moving=false; revealed=show; pos=from=show?1.0:0.0;
    }
    void advance(double now) {
        if (!moving) return;
        double unit=std::clamp((now-since)/duration,0.,1.);
        // Limited initial velocity, continuous deceleration at the upper edge.
        // In the first quarter, travel 23%, instead of the old 58%.
        double curve=unit*(0.55+unit*(1.90-1.45*unit));
        pos=from+((revealed?1.:0.)-from)*curve;
        if (unit>=1.) snap(revealed);
    }
    // Keep normal refresh timing, but don't spend the whole animation while
    // the shell isn't drawing or this thread isn't being scheduled.
    void pace(double now,double period,bool stalled) {
        if(!moving)return;
        const double budget=stalled?0.:std::max(16.,period*2.);
        since+=std::max(0.,now-lastFrame-budget);
        lastFrame=now;
    }
    void aim(bool show,double now,int ms) {
        advance(now);
        if (show==revealed) return;
        from=pos;
        since=lastFrame=now;
        revealed=show;
        duration=ms*std::sqrt(std::abs((show?1.:0.)-from));
        moving=duration>0.5;
        if (!moving) snap(show);
    }
    int top(Area a) const {
        return a.bottom-(int)std::lround(pos*a.height);
    }
};
}
