#pragma once
// Scope is one immediate D3D11 frame. Never use a later UI draw as a fallback
// after the first recognized draw, including when that draw was offscreen.
struct FrameRoute {
    bool aoTried=false,hudSeen=false,noHUD=false,secondary=false,familyRan=false;
    bool canArm() const {return !aoTried && !hudSeen && !noHUD;}
    bool claimAO(){if(!canArm())return false;aoTried=true;return true;}
    bool firstHUD(){if(hudSeen||noHUD)return false;hudSeen=true;return true;}
    bool claimNoHUD(bool confirmedHidden=false){if(hudSeen||noHUD||(secondary&&!confirmedHidden))return false;noHUD=true;return true;}
};
