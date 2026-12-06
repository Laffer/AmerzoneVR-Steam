#pragma once
namespace flatfog {
bool Install();
bool Available();
bool Disabled();
void Configure(bool disabled);
void Frame(bool immersive);
}
