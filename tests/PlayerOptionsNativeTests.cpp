#include <cassert>
#include <cstdio>
namespace playeroptions {bool NativeSelfTest();bool CursorSelfTest();bool CursorMoveSelfTest();bool BodyQuerySelfTest();}
int main(){assert(playeroptions::NativeSelfTest());assert(playeroptions::CursorSelfTest());assert(playeroptions::CursorMoveSelfTest());assert(playeroptions::BodyQuerySelfTest());puts("PASS actual camera/nullable ABI, cursor caller checks and12-byte Vector3 axis routing: horizontal mouse/pad camera deltas retained, vertical cursor moves, native-free/off/F3/other cameras forward unchanged; centered-cursor restoration and body query regression.");}
