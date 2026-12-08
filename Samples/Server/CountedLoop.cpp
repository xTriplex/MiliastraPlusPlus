#include <MiliastraPlusPlusAuthoring.h>

namespace Samples::Server
{
    void OnLoopRequested()
    {
        int LastIndex = MiliastraPlusPlus::Authoring::ReadPersistentInteger("LastIndex", 0);
        for (int Index = 0; Index < 3; ++Index)
        {
            MiliastraPlusPlus::Authoring::WritePersistentInteger("LastIndex", Index);
        }

        MiliastraPlusPlus::Authoring::PrintString("counted loop complete");
    }
}
