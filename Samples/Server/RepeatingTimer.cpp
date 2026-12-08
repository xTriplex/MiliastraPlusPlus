#include <MiliastraPlusPlusAuthoring.h>

namespace Samples::Server
{
    void OnWaveStart()
    {
        MiliastraPlusPlus::Authoring::StartRepeatingTimer("WaveSpawn");
    }

    void OnWaveTick()
    {
        MiliastraPlusPlus::Authoring::PrintString("Wave timer tick");
    }
}
