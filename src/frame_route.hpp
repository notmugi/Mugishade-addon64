#pragma once
// Any HUD candidate closes geometry capture and bars the no-HUD fallback.
// Only a supported back-buffer HUD target claims the late dispatch.
struct FrameRoute {
    bool aoTried=false,hudSeen=false,hudClaimed=false,noHUD=false,secondary=false,familyRan=false;
    bool canArm() const {return !aoTried && !hudSeen && !noHUD;}
    bool claimAO(){if(!canArm())return false;aoTried=true;return true;}
    bool seekingHUD() const {return !hudClaimed && !noHUD;}
    bool observeHUD(){if(!seekingHUD())return false;hudSeen=true;return true;}
    bool claimVisibleHUD(){if(!hudSeen || !seekingHUD())return false;hudClaimed=true;return true;}
    bool claimNoHUD(bool confirmedHidden=false){if(hudSeen||noHUD||(secondary&&!confirmedHidden))return false;noHUD=true;return true;}
};
