#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace graphics72 {
enum class Number {Integer,Float,Boolean};
struct Leaf {void* data{};Number type{};size_t count{},stride{};};
class AssetPath {
public:
    bool Compile(void* rootClass,const char* path,size_t count);
    Leaf Resolve(void* object) const;
    bool Write(void* object,const float* values,void* original) const;
private:
    struct Step {size_t offset{},capacity{};void* targetClass{};bool reference{};};
    std::vector<Step> steps;
    void* rootClass{};Number type{};size_t count{},stride{};bool array{};
};
bool InitializeReflection();
#ifdef AMERZONE_GRAPHICS_ACCESS_TESTS
struct TestReflection {
    void*(*classFromType)(void*);bool(*valueType)(void*);bool(*enumType)(void*);
    uint32_t(*instanceSize)(void*);int32_t(*elementSize)(void*);
};
void InitializeTestReflection(TestReflection api);
#endif
}
