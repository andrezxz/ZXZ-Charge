#include "../src/updates.h"
#include <cassert>
#include <cstdio>
int main(int argc,char**){
    using namespace updates;
    assert(Parse("{\"tag_name\": \"v2.1.2\"}")==current);
    assert(Parse("\"tag_name\":\"v2.10.0\"")>current);
    assert(Parse("\"tag_name\":\"v2.1.0\"")<current);
    assert(Parse("\"tag_name\":\"v2.1.2-beta\"")==0);
    assert(!Parse("{}") && !Parse("\"tag_name\":\"v2.9999.0\""));
    assert(Delay(day+9,10)==1 && !Delay(day+10,10) && !Delay(50,55));
    assert(Format(current)==L"2.1.2");
    if(argc>1){Configure(); auto v=Latest(); wprintf(L"GitHub %ls\n",Format(v).c_str());return v==current?0:1;}
    puts("PASS version and interval");
}
