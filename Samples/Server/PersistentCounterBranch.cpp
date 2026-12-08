#include <MiliastraPlusPlusAuthoring.h>

namespace Samples::Server
{
    void OnCounterChecked()
    {
        int SpawnCount = MiliastraPlusPlus::Authoring::ReadPersistentInteger("SpawnCount", 7);
        const int PreviousSpawnCount = SpawnCount;
        SpawnCount += 1;
        MiliastraPlusPlus::Authoring::WritePersistentInteger("SpawnCount", SpawnCount);

        if (PreviousSpawnCount > 8)
        {
            MiliastraPlusPlus::Authoring::PrintString("SpawnCount is above eight");
        }
        else
        {
            MiliastraPlusPlus::Authoring::PrintString("SpawnCount is eight or below");
        }

        MiliastraPlusPlus::Authoring::PrintString("Counter check completed");
    }
}
