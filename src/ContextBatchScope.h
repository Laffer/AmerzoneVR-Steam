#pragma once
#include <d3d11_4.h>

namespace contextbatch {
// Protection stays enabled. Holding the documented recursive critical section
// avoids repeatedly acquiring its uncontended outer ownership for each call.
// Keep the scope inside a completed native draw packet, never across frames,
// Unity command-queue reads, XR waits or main-thread work submission.
class Scope {
    ID3D11Multithread* protection_{};
public:
    explicit Scope(ID3D11Multithread* protection):protection_(protection) { if(protection_) protection_->Enter(); }
    ~Scope() { if(protection_) protection_->Leave(); }
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
}
