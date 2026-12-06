#include "GraphicsAccess.h"
#include "Il2Cpp.h"
#include <cmath>
#include <limits>
namespace graphics72 {namespace {
void*(*classFromType)(void*);bool(*valueType)(void*);bool(*enumType)(void*);
uint32_t(*instanceSize)(void*);int32_t(*elementSize)(void*);
void* Field(void* cls,const char* name){for(auto c=cls;c;c=il::class_get_parent(c))if(auto f=il::class_get_field_from_name(c,name))return f;return nullptr;}
bool IsA(void* cls,void* base){for(auto c=cls;c;c=il::class_get_parent(c))if(c==base)return true;return false;}
size_t Size(void* cls){if(!valueType(cls))return instanceSize(cls);uint32_t alignment{};return il::class_value_size(cls,&alignment);}
bool Numeric(const std::string& name,void* cls,Number& type,size_t& stride) {
    if(name=="System.Single"){type=Number::Float;stride=4;return true;}
    if(name=="System.Boolean"){type=Number::Boolean;stride=1;return true;}
    if(name=="System.Int32"||name=="System.UInt32"||enumType(cls)){
        uint32_t align{};if(il::class_value_size(cls,&align)!=4)return false;
        type=Number::Integer;stride=4;return true;
    }return false;
}
}
bool InitializeReflection(){
    auto module=GetModuleHandleW(L"GameAssembly.dll");
    classFromType=reinterpret_cast<decltype(classFromType)>(GetProcAddress(module,"il2cpp_class_from_type"));
    valueType=reinterpret_cast<decltype(valueType)>(GetProcAddress(module,"il2cpp_class_is_valuetype"));
    enumType=reinterpret_cast<decltype(enumType)>(GetProcAddress(module,"il2cpp_class_is_enum"));
    instanceSize=reinterpret_cast<decltype(instanceSize)>(GetProcAddress(module,"il2cpp_class_instance_size"));
    elementSize=reinterpret_cast<decltype(elementSize)>(GetProcAddress(module,"il2cpp_array_element_size"));
    return classFromType&&valueType&&enumType&&instanceSize&&elementSize;
}
#ifdef AMERZONE_GRAPHICS_ACCESS_TESTS
void InitializeTestReflection(TestReflection api){classFromType=api.classFromType;valueType=api.valueType;enumType=api.enumType;instanceSize=api.instanceSize;elementSize=api.elementSize;}
#endif
bool AssetPath::Compile(void* root,const char* path,size_t expected) {
    steps.clear();rootClass=nullptr;count=expected;array=false;
    if(!classFromType||!root||!expected||expected>4)return false;
    auto cls=root;std::string text=path;size_t start{};
    for(;;){
        const auto end=text.find('.',start);auto name=text.substr(start,end-start);
        auto field=Field(cls,name.c_str());if(!field)return false;
        auto fieldType=il::field_get_type(field);auto target=classFromType(fieldType);if(!target)return false;
        const auto typeName=il::Type(fieldType);const size_t base=valueType(cls)?sizeof(il::Object):0;
        const size_t fieldOffset=il::field_get_offset(field);if(fieldOffset<base)return false;
        const size_t offset=fieldOffset-base,capacity=Size(cls);
        const bool ref=!valueType(target);const size_t width=ref?sizeof(void*):Size(target);
        if(!width||offset>capacity||width>capacity-offset)return false;
        steps.push_back({offset,capacity,target,ref});
        if(end==std::string::npos){
            if(typeName.ends_with("[]")){
                array=true;auto element=typeName.substr(0,typeName.size()-2);
                if(element=="System.Single"){type=Number::Float;stride=4;}
                else if(element=="System.Int32"||element=="System.UInt32"){type=Number::Integer;stride=4;}
                else if(element=="System.Boolean"){type=Number::Boolean;stride=1;}
                else return false;
            }else if(expected!=1||!Numeric(typeName,target,type,stride))return false;
            rootClass=root;return true;
        }
        if(typeName.ends_with("[]"))return false;
        cls=target;start=end+1;
    }
}
Leaf AssetPath::Resolve(void* object)const {
    if(!rootClass||!object||!IsA(static_cast<il::Object*>(object)->klass,rootClass))return {};
    auto address=static_cast<uint8_t*>(object);
    for(size_t i=0;i<steps.size();++i){const auto& step=steps[i];address+=step.offset;
        if(i+1==steps.size()){
            if(array){auto a=*reinterpret_cast<il::Array**>(address);
                if(!a||!IsA(a->klass,step.targetClass)||a->length!=count||elementSize(a->klass)!=stride)return {};
                address=reinterpret_cast<uint8_t*>(a)+offsetof(il::Array,items);
            }return {address,type,count,stride};
        }
        if(step.reference){auto next=*reinterpret_cast<il::Object**>(address);
            if(!next||!IsA(next->klass,step.targetClass))return {};address=reinterpret_cast<uint8_t*>(next);}
    }return {};
}
bool AssetPath::Write(void* object,const float* values,void* original)const {
    const auto leaf=Resolve(object),source=Resolve(original);
    // Unity's serialized clone must own its numeric branches. A shared array
    // must never let a custom setting mutate the original game preset.
    if(!leaf.data||!source.data||leaf.data==source.data)return false;
    for(size_t i=0;i<count;++i)if(!std::isfinite(values[i])||
        (type==Number::Integer&&(values[i]<-2147483520.f||values[i]>2147483520.f))||
        (type==Number::Boolean&&values[i]!=0&&values[i]!=1))return false;
    for(size_t i=0;i<count;++i){auto dest=static_cast<uint8_t*>(leaf.data)+i*stride;
        if(type==Number::Float)std::memcpy(dest,&values[i],4);
        else if(type==Number::Boolean){const bool value=values[i]!=0;std::memcpy(dest,&value,1);}
        else{const int32_t value=static_cast<int32_t>(values[i]);std::memcpy(dest,&value,4);}
    }return true;
}
}
