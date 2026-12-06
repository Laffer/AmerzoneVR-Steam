#pragma once
namespace decalprepass {
bool Install(bool readOnlyAudit=false);
void Begin(void* pipeline,void* leftCamera,void* rightCamera);
void End();
bool Toggle();
bool ToggleEarlyRendererLists();
void Report();
bool StopAudit();
}
