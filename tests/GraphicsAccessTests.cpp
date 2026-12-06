#include "GraphicsAccess.h"
#include "Il2Cpp.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <limits>
namespace {
struct Class;
struct Type {const char* name;Class* klass;};
struct Field {const char* name;size_t offset;Type type;};
struct Class {bool value{},enumeration{};uint32_t size{};int32_t stride{};Class* parent{};std::vector<Field*> fields;};
struct Array : il::Object {void* bounds{};uintptr_t length=3;int32_t data[3]{};};
struct Child : il::Object {Array* array{};};
struct Inline {float scalar{};bool flag{};Child* child{};};
struct Root : il::Object {Inline settings{};};
Class rootClass,inlineClass,childClass,arrayClass,floatClass,boolClass,otherClass;
Class* C(void* p){return static_cast<Class*>(p);}
}
int main(){
    using namespace graphics72;
    rootClass.size=sizeof(Root);inlineClass.value=true;inlineClass.size=sizeof(Inline);childClass.size=sizeof(Child);
    floatClass.value=true;floatClass.size=4;boolClass.value=true;boolClass.size=1;arrayClass.stride=4;
    Field settings{"settings",offsetof(Root,settings),{"Inline",&inlineClass}};
    Field scalar{"scalar",16+offsetof(Inline,scalar),{"System.Single",&floatClass}};
    Field flag{"flag",16+offsetof(Inline,flag),{"System.Boolean",&boolClass}};
    Field child{"child",16+offsetof(Inline,child),{"Child",&childClass}};
    Field array{"values",offsetof(Child,array),{"System.Int32[]",&arrayClass}};
    rootClass.fields={&settings};inlineClass.fields={&scalar,&flag,&child};childClass.fields={&array};
    il::class_get_parent=[](void* c)->void*{return C(c)->parent;};
    il::class_get_field_from_name=[](void* c,const char* name)->void*{for(auto f:C(c)->fields)if(!strcmp(f->name,name))return f;return nullptr;};
    il::field_get_offset=[](void* p)->size_t{return static_cast<Field*>(p)->offset;};
    il::field_get_type=[](void* p)->void*{return &static_cast<Field*>(p)->type;};
    il::type_get_name=[](void* p)->char*{const char* text=static_cast<Type*>(p)->name;const auto n=strlen(text)+1;auto copy=static_cast<char*>(malloc(n));memcpy(copy,text,n);return copy;};
    il::free=[](void* p){free(p);};
    il::class_value_size=[](void* p,uint32_t*)->int{return int(C(p)->size);};
    InitializeTestReflection({[](void* p)->void*{return static_cast<Type*>(p)->klass;},[](void* p){return C(p)->value;},[](void* p){return C(p)->enumeration;},[](void* p){return C(p)->size;},[](void* p){return C(p)->stride;}});
    Array originalArray,cloneArray;originalArray.klass=cloneArray.klass=&arrayClass;originalArray.data[0]=1;cloneArray.data[0]=1;
    Child originalChild,cloneChild;originalChild.klass=cloneChild.klass=&childClass;originalChild.array=&originalArray;cloneChild.array=&cloneArray;
    Root original,clone;original.klass=clone.klass=&rootClass;original.settings.child=&originalChild;clone.settings.child=&cloneChild;
    AssetPath p;assert(p.Compile(&rootClass,"settings.child.values",3));float values[]{4,8,16};
    assert(p.Write(&clone,values,&original));assert(cloneArray.data[2]==16&&originalArray.data[0]==1&&originalArray.data[2]==0);
    cloneChild.array=&originalArray;assert(!p.Write(&clone,values,&original));assert(originalArray.data[0]==1);cloneChild.array=&cloneArray;
    cloneArray.length=4;assert(!p.Resolve(&clone).data);cloneArray.length=3;
    cloneArray.klass=&otherClass;assert(!p.Resolve(&clone).data);cloneArray.klass=&arrayClass;
    clone.settings.child=nullptr;assert(!p.Resolve(&clone).data);clone.settings.child=&cloneChild;
    clone.klass=&otherClass;assert(!p.Resolve(&clone).data);clone.klass=&rootClass;
    AssetPath number;assert(number.Compile(&rootClass,"settings.scalar",1));float fraction=.75f;
    assert(number.Write(&clone,&fraction,&original)&&clone.settings.scalar==fraction&&original.settings.scalar==0);
    fraction=std::numeric_limits<float>::quiet_NaN();assert(!number.Write(&clone,&fraction,&original));
    AssetPath boolean;assert(boolean.Compile(&rootClass,"settings.flag",1));float yes=1,nope=2;
    assert(boolean.Write(&clone,&yes,&original)&&clone.settings.flag&&!original.settings.flag);assert(!boolean.Write(&clone,&nope,&original));
    scalar.offset=4096;assert(!number.Compile(&rootClass,"settings.scalar",1));
    assert(!p.Compile(&rootClass,"settings.child.missing",3));
    puts("PASS actual graphics accessor: nested value-header offsets, reference/class traversal, deep-clone isolation, array type/count/stride checks, shared original protection, scalar/boolean writes, NaN and out-of-bounds metadata rejection.");
}
