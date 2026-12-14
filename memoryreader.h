#ifndef MEMORYREADER_H
#define MEMORYREADER_H

#include <QObject>
#include <QList>
#include <QQueue>
#include "rc_internal.h"
#include "raclient.h"
#include "rastructs.h"

class MemoryReader : public QObject {
    Q_OBJECT

public:
    explicit MemoryReader(QObject *parent = nullptr);
    void initTriggers(const QString& richPresence, const unsigned int& ramSize, const bool customFirmware);
    QList<QPair<unsigned int, unsigned int>> getUniqueMemoryAddresses();
    void writeMemory(QByteArray& data);
    bool processFrames(uint frames);
    void resetRuntimeData();
    static uint32_t peek(uint32_t address, uint32_t num_bytes, void* ud);

signals:
    void updateRichPresence(const QString& status);

private:
    struct TriggerData
    {
        void* parseBuffer;
        rc_trigger_with_memrefs_t* triggerData;
    };
    struct RichPresenceData
    {
        void* parseBuffer;
        rc_richpresence_with_memrefs_t* data;
    };
    ~MemoryReader();
    void setAchievementInfo(const unsigned int& id, const AchievementInfoType& infotype, const int& value);
    bool decrementAddressCounts(rc_memrefs_t &memrefs);
    void remapTriggerAddresses(bool modified);
    void mergeAddresses(const unsigned int blockSize);
    void buildUniqueMemoryAddresses();
    void buildUniqueAddresses(rc_memref_list_t* memref_list);
    void buildUniqueAddresses(rc_modified_memref_list_t* memref_list);
    void rebuildUniqueAddresses();
    void checkAddresses();
    QList<QPair<unsigned int, unsigned int>> uniqueMemoryAddresses;
    QMap<unsigned int, unsigned int> uniqueAddresses;
    QMap<unsigned int, unsigned int> addressesSeenSizes;
    QMap<unsigned int, TriggerData> achievementTriggers;
    AchievementModel* achievementModel;
    RAClient* raclient;
    RichPresenceData mem_richpresence;
    std::array<char, 256> oldRP{};
    int rpState{};
    memory_t mem;
    uint sram_size;
    bool rebuildUMA;
    bool cfw;
    uint currentFrame;
};


#endif // MEMORYREADER_H
