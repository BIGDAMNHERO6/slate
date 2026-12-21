#include "../pc/common/profiles.h"
#include <cstdio>
using namespace tp;
int main(){ remove("/tmp/tl.txt");
  { Log& l=Log::get(); l.setFile("/tmp/tl.txt","Run 1"); l.pc("hello one"); l.add("Tablet","from tablet"); l.crash("Crashed: test"); }
  Log& l=Log::get(); l.clear(); l.setFile("/tmp/tl.txt","Run 2"); l.pc("hello two");
  for(auto& x: l.snapshot()) printf("[%s|%s] %s\n",x.time.c_str(),x.source.c_str(),x.text.c_str()); }
