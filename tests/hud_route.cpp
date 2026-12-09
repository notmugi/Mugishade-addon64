#include "../src/frame_route.hpp"
#include <cassert>
int main(){
 FrameRoute r;
 assert(r.observeHUD()); // offscreen: no validated view
 assert(!r.canArm() && !r.claimNoHUD(true));
 assert(r.seekingHUD() && r.observeHUD()); // same frame, back-buffer candidate
 assert(r.claimVisibleHUD());
 assert(!r.observeHUD() && !r.claimVisibleHUD() && !r.claimNoHUD());
 r={}; assert(r.claimNoHUD() && !r.observeHUD());
 r={}; assert(r.observeHUD() && r.claimVisibleHUD());
}
