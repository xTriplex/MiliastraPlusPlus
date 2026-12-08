#include <MiliastraPlusPlusAuthoring.h>

namespace Samples::Server
{
    // The event node exposes entity and GUID outputs; this zero-argument handler leaves both unused.
    void OnCreated()
    {
        MiliastraPlusPlus::Authoring::IncrementPersistentInteger("SpawnCount", 7);
        MiliastraPlusPlus::Authoring::PrintString("Miliastra++ entity-created handler ran");
    }
}
