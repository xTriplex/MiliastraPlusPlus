#include "MiliastraPlusPlusAuthoring.h"

namespace Samples::Client
{
    bool KeepCursorActiveEntity()
    {
        const bool CursorIsActive = MiliastraPlusPlus::Authoring::IsCursorActive();
        return CursorIsActive;
    }
}
