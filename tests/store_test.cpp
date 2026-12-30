#include "../pc/common/profiles.h"
#include <cstdio>
using namespace tp;
int main(){ ProfileStore a; Profile p=ProfileStore::defaults("Clip Studio Paint","clipstudiopaint.exe"); p.path="C:\\Program Files\\CELSYS\\CLIP STUDIO PAINT.exe";
  p.curve.pts={{0.05f,0},{0.3f,0.5f},{0.6f,0.7f},{1,1}}; p.slots[2].enabled=true; p.slots[2].icon="eyedropper"; p.slots[2].name="Pick"; p.slots[2].vk='I'; p.slots[2].keyLabel="I"; p.penMode=PEN_SHORTCUT;
  p.areaMode=AREA_CUSTOM; p.area={100,50,1380,850}; p.slots[4].vk=kVkSwitchArea; p.slots[4].icon="area";
  a.list.push_back(p); a.save("/tmp/prof.txt"); ProfileStore b; bool ok=b.load("/tmp/prof.txt");
  auto&q=b.list.back(); bool same= ok && b.list.size()==2 && q.curve.pts.size()==4 && std::abs(q.curve.pts[2].second-0.7f)<1e-3 && q.slots[1].vk=='Y' && q.penMode==PEN_SHORTCUT && q.areaMode==AREA_CUSTOM && q.area.r==1380 && q.area.valid() && q.slots[4].vk==kVkSwitchArea && b.list[0].areaMode==AREA_MAIN;
  // old 0.2 file with a three-point curve still loads
  FILE* f=fopen("/tmp/old.txt","w"); fputs("[profile]\nname=Global\nexe=\npath=\ncurve=0.0500 0.0000 0.4000 0.5800 1.0000 1.0000\n",f); fclose(f);
  ProfileStore c; bool ok2=c.load("/tmp/old.txt") && c.list[0].curve.pts.size()==3;
  printf(same&&ok2?"STORE OK\n":"STORE FAIL\n"); return !(same&&ok2); }
