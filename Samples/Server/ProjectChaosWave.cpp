#include <MiliastraPlusPlusAuthoring.h>

namespace Samples::Server
{
    void OnWaveStartSignal()
    {
        MiliastraPlusPlus::Authoring::StartRepeatingTimer("ChaosWave");
    }

    void OnWaveTick()
    {
        MiliastraPlusPlus::Authoring::SpawnRandomPrefabFromLists("EnemyPrefabs", "SpawnPointGuids");
    }
}
