#include "game_app.h"
#include "platform/main.h"

using namespace px;

#ifdef _WIN32
// Laptops with two GPUs (like an RTX 3050 laptop) otherwise run the game on the weaker
// integrated one. These exported symbols ask the NVIDIA / AMD drivers for the discrete GPU.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char** argv) {
    GameApp app;
    return app.run(argc, argv);
}
