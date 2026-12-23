// Host-side allocator regression. Never executes generated ARM instructions.
#include "../src/hooks.cpp"
#include <cassert>
#include <set>
extern "C" void log_line(int, const char*, ...) {}
int main() {
    size_t size = page_size();
    auto* code = static_cast<uint32_t*>(mmap(nullptr,size,PROT_READ|PROT_WRITE,
        MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
    assert(code != MAP_FAILED);
    size_t capacity = size / slot_size;
    for (size_t i=0; i<=capacity; ++i) code[i] = 0xd503201f;
    std::set<void*> slots;
    for (size_t i=0; i<=capacity; ++i) {
        void* original = nullptr;
        void* p = hook_publish(code+i,code,&original);
        assert(p && p==original && slots.insert(p).second);
        assert(read32(p)==0xd503201f);
        if (i<capacity) assert(!pages[1].base);
        if (i==3) {
            assert(!hook_publish(reinterpret_cast<char*>(code+4)+1,code,nullptr));
            assert(pages[0].used==4*slot_size);
            assert(read32(p)==0xd503201f);
        }
    }
    assert(pages[1].used==slot_size);
    assert(!pages[1].candidate(uint64_t(pages[1].base)+0x10000000));
    printf("%zu hooks across two pages, alignment and range checks passed\n", slots.size());
}
