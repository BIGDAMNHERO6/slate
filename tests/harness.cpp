#include <cstdlib>
#include "../pc/common/core.h"
#include <cstdio>
#include <unistd.h>
using namespace tp;
struct P : Platform {
  Server* s=nullptr;
  void onPen(const PenState& p) override { printf("PEN range=%d contact=%d barrel=%d x=%.3f y=%.3f p=%.3f\n",p.inRange,p.contact,p.barrel,p.x,p.y,p.pressure); fflush(stdout);}
  void onTouch(const TouchPoint* t,int n) override { printf("TOUCH n=%d", n); for(int i=0;i<n;i++) printf(" [%d %.2f %.2f]",t[i].id,t[i].x,t[i].y); printf("\n"); fflush(stdout);}
  void onKey(int m,int vk) override { printf("KEY mods=%d vk=%d\n",m,vk); fflush(stdout);}
  void onButton(int i) override { printf("BUTTON %d\n",i); fflush(stdout);}
  void onStateChanged() override { auto st=s->status(); printf("STATE connected=%d usb=%d dev=%s batt=%d chg=%d recon=%d bg=%d nodata=%d tcppen=%d\n",st.connected,st.usb,st.device.c_str(),st.battery,st.charging,st.reconnecting,st.background,st.nodata,st.penOverTcp); fflush(stdout);}
  void onPairingRequest(const std::string& d,const std::string& c) override { printf("PAIRREQ %s %s\n",d.c_str(),c.c_str()); fflush(stdout); s->answerPairing(true);}
  void onPairingClosed() override { printf("PAIRCLOSED\n"); fflush(stdout);}
  void onLowBattery(int p,const std::string& d) override { printf("LOWBATT %d %s\n",p,d.c_str()); fflush(stdout);}
  void savePaired(const std::vector<PairedTablet>& l) override { printf("SAVEPAIRED %zu\n",l.size()); fflush(stdout);}
  std::string today() override { return "2026-11-21"; }
};
int main(int argc,char**argv){ P p; Server s(&p); p.s=&s; s.setMonitor(2560,1440,1);
  s.setButtons({{true,"undo",""},{true,"redo",""},{true,"eyedropper","Eyedropper"},{false,"",""},{false,"",""}});
  s.start("TESTPC","linux"); sleep(argc>1?atoi(argv[1]):12); s.stop(); }
