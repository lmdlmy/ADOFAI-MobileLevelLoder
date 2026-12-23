#include "../src/local_chart_key.hpp"
#include <cassert>
#include <cstring>
int main() {
    int a=0,b=0;
    for (unsigned mask=0; mask<16; ++mask) {
        assert(local_chart::needs_key(&a,&a,mask&8,mask&1,mask&2,mask&4)==(mask==0));
        assert(!local_chart::needs_key(&a,&b,mask&8,mask&1,mask&2,mask&4));
    }
    assert(!local_chart::needs_key(nullptr,nullptr,false,false,false,false));
    uint16_t path[]={0x8c31,'/','a'};
    char first[32], retry[32], other[32];
    local_chart::make_key(path,3,first);
    local_chart::make_key(path,3,retry);
    path[0]++;
    local_chart::make_key(path,3,other);
    assert(first[0] && !strcmp(first,retry) && strcmp(first,other));
}
