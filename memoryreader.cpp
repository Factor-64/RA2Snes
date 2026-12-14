#include "memoryreader.h"
#include "rc_internal.h"
#include "rc_runtime_types.h"
#include <QElapsedTimer>
//#include <QDebug>

MemoryReader::MemoryReader(QObject *parent) : QObject(parent) {
    mem_richpresence.parseBuffer = nullptr;
    mem_richpresence.data = nullptr;
    mem.ram = nullptr;
    mem.size = 0;
    rpState = 0;
    oldRP = {};
    uniqueMemoryAddresses.clear();
    achievementTriggers.clear();
    uniqueAddresses.clear();
    addressesSeenSizes.clear();
    cfw = false;
    rebuildUMA = false;
    currentFrame = 0;
    achievementModel = AchievementModel::instance();
    raclient = RAClient::instance();
}

void MemoryReader::initTriggers(const QString& richPresence, const unsigned int& ramSize, const bool customFirmware)
{
    auto achievements = achievementModel->getAchievements();
    uniqueAddresses.clear();
    cfw = customFirmware;
    currentFrame = 0;
    for (auto it = achievementTriggers.begin(); it != achievementTriggers.end(); ++it)
    {
        free(it.value().parseBuffer);
        free(it.value().triggerData);
    }

    if (mem.ram != nullptr)
    {
        delete[] mem.ram;
        mem.ram = nullptr;
        mem.size = 0;
    }

    constexpr uint32_t WRAM_SIZE = 256 * 1024;
    mem.size = WRAM_SIZE + ramSize;
    mem.ram = new uint8_t[mem.size];
    sram_size = ramSize;

    if(mem_richpresence.parseBuffer != nullptr && mem_richpresence.data != nullptr)
    {
        free(mem_richpresence.data);
        free(mem_richpresence.parseBuffer);
        mem_richpresence.parseBuffer = nullptr;
        mem_richpresence.data = nullptr;
    }

    achievementTriggers.clear();
    rpState = 0;
    oldRP = {};

    for (int i = 0; i < achievements.size(); ++i)
    {
        const AchievementInfo& achievement = achievements[i];
        if(achievement.id == 101000001 || achievement.unlocked)
            continue;
        QByteArray data = achievement.mem_addr.toLocal8Bit();
        const char* mem_addr = data.constData();

        size_t trigger_size = rc_trigger_size(mem_addr);
        void* trigger_buffer = malloc(trigger_size);
        rc_trigger_t* trigger = rc_parse_trigger(trigger_buffer, mem_addr, nullptr, 0);
        rc_memrefs_t* memrefs = rc_trigger_get_memrefs(trigger);

        if (trigger->measured_target != 0)
        {
            setAchievementInfo(achievement.id, Target, trigger->measured_target);

            if (achievement.unlocked)
            {
                setAchievementInfo(achievement.id, Percent, 100);
                setAchievementInfo(achievement.id, Value, trigger->measured_target);
                free(trigger_buffer);
                continue;
            }
        }

        trigger->measured_value = achievement.value;

        rc_trigger_with_memrefs_t* mem_trigger = (rc_trigger_with_memrefs_t*)malloc(sizeof(rc_trigger_with_memrefs_t));
        mem_trigger->trigger = *trigger;
        mem_trigger->memrefs = *memrefs;

        TriggerData tdata;
        tdata.parseBuffer = trigger_buffer;
        tdata.triggerData = mem_trigger;

        achievementTriggers.insert(achievement.id, tdata);

        rc_memref_list_t* memref_list = &mem_trigger->memrefs.memrefs;
        buildUniqueAddresses(memref_list);
        rc_modified_memref_list_t* modified_list = &mem_trigger->memrefs.modified_memrefs;
        buildUniqueAddresses(modified_list);
    }

    if(!richPresence.isEmpty())
    {
        QByteArray rc = richPresence.toUtf8();
        const char* script = rc.constData();
        int size = rc_richpresence_size(script);
        if(size > 0)
        {
            char* buffer;
            buffer = (char*)malloc(size + 4);
            mem_richpresence.data = (rc_richpresence_with_memrefs_t*)malloc(sizeof(rc_richpresence_with_memrefs_t));
            rc_richpresence_t* richpresence = rc_parse_richpresence(buffer, script, nullptr, 0);
            rc_memrefs_t* memrefs = rc_richpresence_get_memrefs(richpresence);
            mem_richpresence.data->memrefs = *memrefs;
            mem_richpresence.data->richpresence = *richpresence;
            rc_memref_list_t* memref_list = &mem_richpresence.data->memrefs.memrefs;
            buildUniqueAddresses(memref_list);
            rc_modified_memref_list_t* modified_list = &mem_richpresence.data->memrefs.modified_memrefs;
            buildUniqueAddresses(modified_list);
            mem_richpresence.parseBuffer = buffer;
        }
    }

    buildUniqueMemoryAddresses();
}

void MemoryReader::buildUniqueAddresses(rc_memref_list_t* memref_list)
{
    do {
        rc_memref_t* memref = memref_list->items;
        const rc_memref_t* memref_stop = memref + memref_list->count;
        uint32_t value;

        for (; memref < memref_stop; ++memref) {
            if (memref->value.type == RC_VALUE_TYPE_NONE)
                continue;

            unsigned int requiredSize = memref->value.size + 1;
            unsigned int &entry = uniqueAddresses[memref->address];
            if (entry < requiredSize)
                entry = requiredSize;
        }

        memref_list = memref_list->next;
    } while (memref_list);
}

void MemoryReader::buildUniqueAddresses(rc_modified_memref_list_t* modified_memref_list)
{
    if (modified_memref_list->count) {
        do {
            rc_modified_memref_t* modified_memref = modified_memref_list->items;
            const rc_modified_memref_t* modified_memref_stop = modified_memref + modified_memref_list->count;

            for (; modified_memref < modified_memref_stop; ++modified_memref) {
                unsigned int requiredSize = modified_memref->memref.value.size + 1;
                unsigned int &entry = uniqueAddresses[modified_memref->memref.address];
                if (entry < requiredSize)
                    entry = requiredSize;
            }

            modified_memref_list = modified_memref_list->next;
        } while (modified_memref_list);
    }
}

void MemoryReader::rebuildUniqueAddresses()
{
    //qDebug() << "BEFORE UA" << uniqueAddresses;
    uniqueAddresses.clear();
    for(auto it = achievementTriggers.begin(); it != achievementTriggers.end(); ++it)
    {
        auto* entry = it.value().triggerData;
        rc_memref_list_t* memref_list = &entry->memrefs.memrefs;
        buildUniqueAddresses(memref_list);
        rc_modified_memref_list_t* modified_list = &entry->memrefs.modified_memrefs;
        buildUniqueAddresses(modified_list);
    }
    rc_memref_list_t* memref_list = &mem_richpresence.data->memrefs.memrefs;
    buildUniqueAddresses(memref_list);
    rc_modified_memref_list_t* modified_list = &mem_richpresence.data->memrefs.modified_memrefs;
    buildUniqueAddresses(modified_list);
    buildUniqueMemoryAddresses();
    //qDebug() << "AFTER UA" << uniqueAddresses;
}

void MemoryReader::buildUniqueMemoryAddresses()
{
    uniqueMemoryAddresses.clear();
    addressesSeenSizes.clear();
    for(auto it = uniqueAddresses.begin(); it != uniqueAddresses.end(); ++it)
    {
        uint addr = (it.key() > 0x1FFFF)
        ? (it.key() % sram_size) + 0xE00000
        : it.key() + 0xF50000;
        uniqueMemoryAddresses.append(qMakePair(addr, it.value()));
    }

    std::sort(uniqueMemoryAddresses.begin(), uniqueMemoryAddresses.end(), [](const auto& a, const auto& b){
        return a.first < b.first;
    });

    if(cfw)
    {
        unsigned int amount = 4;
        while(uniqueMemoryAddresses.size() > 256 && amount < 512)
        {
            mergeAddresses(amount);
            amount += 4;
        }
    }
    else
    {
        mergeAddresses(255);
    }
    rebuildUMA = false;
}

void MemoryReader::mergeAddresses(unsigned int blockSize)
{
    for (int i = 0; i + 1 < uniqueMemoryAddresses.size(); )
    {
        auto &current = uniqueMemoryAddresses[i];
        auto &next    = uniqueMemoryAddresses[i + 1];

        unsigned int currentEnd = current.first + current.second;
        unsigned int gap        = (next.first > currentEnd) ? (next.first - currentEnd) : 0;

        unsigned int totalSize  = current.second + gap + next.second;

        if (totalSize <= blockSize)
        {
            current.second = totalSize;
            uniqueMemoryAddresses.removeAt(i + 1);
        }
        else
        {
            ++i;
        }
    }
}

void MemoryReader::checkAddresses()
{
    for (auto it = addressesSeenSizes.begin(); it != addressesSeenSizes.end();)
    {
        const unsigned int addr = it.key();
        const unsigned int addressSize = uniqueAddresses.value(addr, 0);

        if(addressSize != it.value())
        {
            uniqueAddresses[addr] = it.value();
            rebuildUMA = true;
        }
        ++it;
    }
}

QList<QPair<unsigned int, unsigned int>> MemoryReader::getUniqueMemoryAddresses()
{
    return uniqueMemoryAddresses;
}

// peekb and peek are taken from rcheevos/mock_memory.h
static uint32_t peekb(uint32_t address, memory_t* memory) {
    return address < memory->size ? memory->ram[address] : 0;
}

uint32_t MemoryReader::peek(uint32_t address, uint32_t num_bytes, void* ud) {
    auto* reader = static_cast<MemoryReader*>(ud);
    memory_t* memory = &reader->mem;

    auto it = reader->uniqueAddresses.find(address);
    if(it == reader->uniqueAddresses.end())
    {
        reader->rebuildUMA = true;
        reader->uniqueAddresses[address] = num_bytes;
    }
    else if(it.value() < num_bytes)
    {
        reader->rebuildUMA = true;
        reader->uniqueAddresses[address] = num_bytes;
    }
    reader->addressesSeenSizes[address] = qMax(reader->addressesSeenSizes.value(address), num_bytes);

    switch (num_bytes) {
    case 1: return peekb(address, memory);

    case 2: return peekb(address, memory) |
               peekb(address + 1, memory) << 8;

    case 4: return peekb(address, memory) |
               peekb(address + 1, memory) << 8 |
               peekb(address + 2, memory) << 16 |
               peekb(address + 3, memory) << 24;
    }

    return 0;
}

void MemoryReader::setAchievementInfo(const unsigned int& id, const AchievementInfoType& infotype, const int& value)
{
    switch(infotype)
    {
    case Value:
        achievementModel->updateAchievementValue(id, value);
        break;
    case Percent:
        achievementModel->updateAchievementPercent(id, value);
        break;
    case Primed:
        achievementModel->primeAchievement(id, value);
        break;
    case Target:
        achievementModel->updateAchievementTarget(id, value);
        break;
    }
}

void MemoryReader::writeMemory(QByteArray& data)
{
    uint total = 0;
    for(auto it = uniqueMemoryAddresses.begin(); it != uniqueMemoryAddresses.end(); ++it)
    {
        uint addr = it->first;
        uint size = it->second;
        if(addr >= 0xF50000)
            addr -= 0xF50000;
        else
            addr -= 0xE00000;
        if(total + size > static_cast<uint>(data.size()))
            break;

        if(addr + size <= mem.size)
            memcpy(mem.ram + addr, data.data() + total, size);
        total += size;
    }

    if(mem_richpresence.data != nullptr && mem_richpresence.parseBuffer != nullptr)
    {
        std::array<char, 256> output{};
        int new_state = rc_evaluate_richpresence(&mem_richpresence.data->richpresence, output.data(), output.size(), MemoryReader::peek, this, nullptr);
        if(std::strcmp(output.data(), oldRP.data()) != 0 || rpState != new_state)
        {
            oldRP = output;
            rpState = new_state;
            emit updateRichPresence(QByteArray(output.data()));
        }
    }
}

bool MemoryReader::processFrames(uint frames)
{
    bool rebuild = false;
    while(frames-- > 0)
    {
        ++currentFrame;
        QList<unsigned int> ids;
        for (auto it = achievementTriggers.begin(); it != achievementTriggers.end(); ++it)
        {
            auto* entry = it.value().triggerData;

            rc_trigger_t* trigger = &entry->trigger;

            int old_state = trigger->state;
            uint32_t old_measured_value = trigger->measured_value;
            int new_state = rc_evaluate_trigger(trigger, MemoryReader::peek, this, nullptr);

            if (trigger->measured_value != old_measured_value &&
                old_measured_value != RC_MEASURED_UNKNOWN &&
                trigger->measured_target != 0 &&
                trigger->measured_value <= trigger->measured_target &&
                new_state != RC_TRIGGER_STATE_TRIGGERED &&
                new_state != RC_TRIGGER_STATE_INACTIVE &&
                new_state != RC_TRIGGER_STATE_WAITING)
            {
                const int32_t new_percent =
                    (int32_t)(((quint64)trigger->measured_value * 100) / trigger->measured_target);
                setAchievementInfo(it.key(), Percent, new_percent);
                setAchievementInfo(it.key(), Value, trigger->measured_value);
            }

            if (new_state == old_state)
                continue;

            if (old_state == RC_TRIGGER_STATE_PRIMED)
            {
                setAchievementInfo(it.key(), Primed, false);
            }

            switch (new_state)
            {
            case RC_TRIGGER_STATE_TRIGGERED: {
                raclient->awardAchievement(it.key(), QDateTime::currentDateTime());
                ids.append(it.key());
                break;
            }
            case RC_TRIGGER_STATE_PRIMED:
                setAchievementInfo(it.key(), Primed, true);
                break;

            default:
                break;
            }
        }

        for (auto id : ids)
        {
            auto& data = achievementTriggers[id];
            free(data.triggerData);
            free(data.parseBuffer);
            achievementTriggers.remove(id);
            rebuild = true;
        }
    }
    if(achievementTriggers.empty())
    {
        uniqueMemoryAddresses.clear();
        return true;
    }
    if(rebuild)
    {
        rebuildUniqueAddresses();
        return true;
    }
    if(currentFrame & 63)
    {
        checkAddresses();
    }
    if(rebuildUMA)
    {
        buildUniqueMemoryAddresses();
        return true;
    }

    return false;
}

void MemoryReader::resetRuntimeData()
{
    for (auto it = achievementTriggers.begin(); it != achievementTriggers.end();)
    {
        if(it.value().triggerData != nullptr && it.value().parseBuffer != nullptr)
        {
            it = achievementTriggers.erase(it);
            continue;
        }
        auto* entry = it.value().triggerData;
        rc_trigger_t* trigger = &entry->trigger;
        rc_reset_trigger(trigger);
        ++it;
    }

    if(mem_richpresence.parseBuffer != nullptr && mem_richpresence.data != nullptr)
    {
        rc_reset_richpresence(&mem_richpresence.data->richpresence);
    }
}

MemoryReader::~MemoryReader()
{
    for (auto it = achievementTriggers.begin(); it != achievementTriggers.end(); ++it)
    {
        free(it.value().triggerData);
        free(it.value().parseBuffer);
    }

    achievementTriggers.clear();

    if(mem_richpresence.parseBuffer != nullptr && mem_richpresence.data != nullptr)
    {
        free(mem_richpresence.data);
        free(mem_richpresence.parseBuffer);
        mem_richpresence.parseBuffer = nullptr;
        mem_richpresence.data = nullptr;
    }

    delete[] mem.ram;
}
