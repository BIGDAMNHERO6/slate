// Update check: version parsing and finding "Slate X.Y.Z" in the itch.io devlog page.
#include <cassert>
#include <cstdio>
#include "../pc/common/profiles.h"
using namespace tp;

int main() {
  int v[3];
  assert(parseVersion("1.2.0", v) && v[0] == 1 && v[1] == 2 && v[2] == 0);
  assert(parseVersion(" v1.10\n", v) && v[1] == 10 && v[2] == 0);
  assert(!parseVersion("1", v) && !parseVersion("abc", v) && !parseVersion("1.2.0beta", v));
  assert(newerVersion("1.2.0", "1.1.0") && newerVersion("1.10.0", "1.9.9") && !newerVersion("1.1.0", "1.1.0"));
  assert(!newerVersion("", "1.0.0"));

  std::string page =
      "<title>Slate - Devlog by BIGDAMNHERO6</title>"
      "<a class=\"title\">Slate 1.1.0 is out - turn your Android tablet into a screenless drawing tablet</a>"
      "<a class=\"title\">Slate&nbsp;1.2.0 is out</a> <p>Slates 9.9.9 and slate-9.0.0 and Slate 3.0.0.1 don't count</p>"
      "<p>Slate 1.0 was the first</p>";
  assert(highestSlateVersion(page) == "1.2.0");
  assert(highestSlateVersion("no versions here") == "");
  assert(versionFileValue("1.3.0\n") == "1.3.0");
  assert(versionFileValue("<html>404</html>") == "");

  assert(pickUpdate("1.1.0", page, "") == "1.2.0");          // itch only
  assert(pickUpdate("1.1.0", "", "1.3.0\n") == "1.3.0");    // GitHub only
  assert(pickUpdate("1.1.0", page, "1.3.0") == "1.3.0");    // newer of the two
  assert(pickUpdate("1.2.0", page, "1.2.0") == "");         // up to date
  assert(pickUpdate("1.2.0", "", "") == "");                 // offline
  puts("update_test: ok");
}
