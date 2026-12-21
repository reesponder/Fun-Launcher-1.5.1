#pragma once

#include <vise.hpp>
#include <vise/game_ui.hpp>

namespace expansion {

void start(vise::Host host);
void tick(bool verified, bool controllerConnected, bool scannerEnabled = false);
void stop();
bool hasContextualInteraction();
bool storyUi(vise_gameui_api_v1& table);
uint32_t storyCharacter(vise::NativeHandle ped);
int64_t storyWallet(int64_t delta = 0);

} // namespace expansion
