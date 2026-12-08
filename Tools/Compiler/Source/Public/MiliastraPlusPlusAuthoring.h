#pragma once

namespace MiliastraPlusPlus::Authoring
{
    [[nodiscard]] bool IsCursorActive() noexcept;

    void PrintString(const char* Message) noexcept;

    void IncrementPersistentInteger(const char* Name, int InitialValue, int Amount = 1) noexcept;

    [[nodiscard]] int ReadPersistentInteger(const char* Name, int InitialValue) noexcept;

    void WritePersistentInteger(const char* Name, int Value) noexcept;

    void StartRepeatingTimer(const char* Name) noexcept;

    void SpawnRandomPrefabFromLists(const char* PrefabListName, const char* SpawnPointGuidListName) noexcept;
}
