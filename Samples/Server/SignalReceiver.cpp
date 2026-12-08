#include <MiliastraPlusPlusAuthoring.h>

namespace Samples::Server
{
    void OnWaveStartSignal()
    {
        MiliastraPlusPlus::Authoring::PrintString("Wave start signal received");
    }
}
