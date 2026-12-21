#include "../pc/common/profiles.h"
#include <cstdio>
#include <cmath>
using namespace tp;
int main(){
  int bad=0;
  std::vector<std::vector<std::pair<float,float>>> cs={{{0,0},{1,1}},{{0,0},{.5,.5},{1,1}},{{.1,0},{.3,.6},{.7,.65},{1,1}},
     {{0,0},{.2,.9},{.25,.1},{.3,.95},{1,1}},{{0,.3},{1,.7}},{{0,0},{.1,.1},{.2,.2},{.3,.3},{.4,.4},{.5,.5},{.6,.6},{1,1}}};
  for(auto& p: cs){ Curve c; c.pts=p; c.clampPoints();
    for(int i=0;i<=1000;i++){ float y=c.eval(i/1000.f); if(std::isnan(y)||y<0||y>1){bad++;printf("range\n");break;} }
    for(float f=-1;f<=1.01f;f+=0.25f){ Curve d=c; d.setFeel(f); float g=d.feel(); if(std::isnan(g)) bad++; }
  }
  Curve lin; printf("linear .3->%.3f feel %.2f\n",lin.eval(.3f),lin.feel()); if(std::fabs(lin.eval(.3f)-.3f)>1e-4) bad++;
  Curve h; h.setFeel(.7f); printf("heavy .5->%.3f feel %.2f\n",h.eval(.5f),h.feel()); if(h.eval(.5f)>=.5f||std::fabs(h.feel()-.7f)>.05) bad++;
  Curve s; s.setFeel(-.6f); printf("soft .5->%.3f feel %.2f\n",s.eval(.5f),s.feel()); if(s.eval(.5f)<=.5f) bad++;
  // smoothness: no corner at the middle point (slopes either side match)
  Curve m; m.pts={{0,0},{.4,.7},{1,1}}; float e=1e-3f; float l=(m.eval(.4f)-m.eval(.4f-e))/e, r=(m.eval(.4f+e)-m.eval(.4f))/e; printf("slopes at point %.3f %.3f\n",l,r); if(std::fabs(l-r)>0.05) bad++;
  PenMapper mp; int downs=0, ups=0; mp.sendKey=[&](int,int,bool d){ d?downs++:ups++; };
  Profile p; p.penMode=PEN_SHORTCUT; mp.setProfile(p);
  PenState st; st.inRange=true; st.barrel=true; mp.map(st); mp.map(st); st.barrel=false; mp.map(st); st.barrel=true; mp.map(st); st.inRange=false; mp.map(st);
  if(downs!=2||ups!=2) bad++;
  printf(bad?"CURVE FAIL %d\n":"CURVE OK\n",bad); return bad; }
