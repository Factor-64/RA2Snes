#include "memoryreader.h"
#include "rc_internal.h"
#include "rc_runtime_types.h"
#include <QElapsedTimer>
//#include <QDebug>

MemoryReader::MemoryReader(QObject *parent) : QObject(parent) {
    mem_richpresence = nullptr;
    mem.ram = nullptr;
    mem.size = 0;
    rpState = 0;
    oldRP = {};
    uniqueMemoryAddresses.clear();
    achievementTriggers.clear();
    achievementModel = AchievementModel::instance();
    raclient = RAClient::instance();
}

void MemoryReader::initTriggers(const QList<AchievementInfo>& achievements, const QString& richPresence, const unsigned int& ramSize, const bool customFirmware)
{
    uniqueMemoryAddresses.clear();
    for (auto it = achievementTriggers.begin(); it != achievementTriggers.end(); ++it)
        free(it.value());

    if (mem.ram != nullptr)
    {
        delete[] mem.ram;
        mem.ram = nullptr;
        mem.size = 0;
    }

    constexpr uint32_t WRAM_SIZE = 256 * 1024;
    mem.size = WRAM_SIZE + ramSize;
    mem.ram = new uint8_t[mem.size];

    if(mem_richpresence != nullptr)
    {
        free(mem_richpresence);
        mem_richpresence = nullptr;
    }

    achievementTriggers.clear();
    rpState = 0;
    oldRP = {};

    QMap<unsigned int, unsigned int> uniqueAddresses;
    for (const AchievementInfo& achievement : achievements)
    {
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

        achievementTriggers[achievement.id] = mem_trigger;

        rc_memref_list_t* memref_list = &mem_trigger->memrefs.memrefs;
        for (; memref_list; memref_list = memref_list->next)
        {
            rc_memref_t* memref = memref_list->items;
            const rc_memref_t* memref_end = memref + memref_list->count;

            for (; memref < memref_end; ++memref)
            {
                unsigned int requiredSize = memref->value.size + 1;
                unsigned int &entry = uniqueAddresses[memref->address];
                if (entry < requiredSize)
                    entry = requiredSize;
            }
        }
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
            mem_richpresence = (rc_richpresence_with_memrefs_t*)malloc(sizeof(rc_richpresence_with_memrefs_t));
            rc_richpresence_t* richpresence = rc_parse_richpresence(buffer, script, nullptr, 0);
            rc_memrefs_t* memrefs = rc_richpresence_get_memrefs(richpresence);
            mem_richpresence->memrefs = *memrefs;
            mem_richpresence->richpresence = *richpresence;
            rc_memref_list_t* memref_list = &mem_richpresence->memrefs.memrefs;
            for (; memref_list; memref_list = memref_list->next)
            {
                rc_memref_t* memref = memref_list->items;
                const rc_memref_t* memref_end = memref + memref_list->count;

                for (; memref < memref_end; ++memref)
                {
                    unsigned int requiredSize = memref->value.size + 1;
                    unsigned int &entry = uniqueAddresses[memref->address];
                    if (entry < requiredSize)
                        entry = requiredSize;
                }
            }
        }
    }

    //unsigned int total = 0;
    for(auto it = uniqueAddresses.begin(); it != uniqueAddresses.end(); ++it)
    {
        uint addr = (it.key() > 0x1FFFF)
        ? (it.key() % ramSize) + 0xE00000
        : it.key() + 0xF50000;
        uniqueMemoryAddresses.append(qMakePair(addr, it.value()));
        //total += it.value();
    }
    //qDebug() << uniqueMemoryAddresses << uniqueMemoryAddresses.size();
    //qDebug() << uniqueMemoryAddresses << uniqueMemoryAddresses.size() << total;
    //qDebug() << uniqueMemoryAddresses.size() << total;

    if(customFirmware)
    {
        unsigned int amount = 4;
        while(uniqueMemoryAddresses.size() > 256)
        {
            mergeAddresses(amount);
            amount += 4;
        }
    }
    else
        mergeAddresses(255);

    /*total = 0;
    for (int i = 0; i < uniqueMemoryAddresses.size(); ++i)
    {
        total += uniqueMemoryAddresses[i].second;
    }
    qDebug() << uniqueMemoryAddresses << uniqueMemoryAddresses.size() << total;*/
    //qDebug() << uniqueMemoryAddresses << uniqueMemoryAddresses.size();
    //qDebug() << uniqueMemoryAddresses.size() << total;

    //remapTriggerAddresses(false);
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

QList<QPair<unsigned int, unsigned int>> MemoryReader::getUniqueMemoryAddresses()
{
    return uniqueMemoryAddresses;
}

// peekb and peek are taken from rcheevos/mock_memory.h
static uint32_t peekb(uint32_t address, memory_t* memory) {
    return address < memory->size ? memory->ram[address] : 0;
}

static uint32_t peek(uint32_t address, uint32_t num_bytes, void* ud) {
    memory_t* memory = (memory_t*)ud;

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

bool MemoryReader::decrementAddressCounts(rc_memrefs_t &memrefs)
{
    bool update = false;
    rc_memref_list_t* memref_list = &memrefs.memrefs;
    for (; memref_list; memref_list = memref_list->next)
    {
        rc_memref_t* memref = memref_list->items;
        const rc_memref_t* memref_end = memref + memref_list->count;
        for (; memref < memref_end; ++memref)
        {
            unsigned int addr = addressMap[memref->address];

            for (unsigned int i = 0; i < uniqueMemoryAddresses.size(); )
            {
                unsigned int blockStart = uniqueMemoryAddresses[i].first;
                unsigned int blockSize = uniqueMemoryAddresses[i].second;
                unsigned int blockEnd = (blockStart + blockSize) - 1;

                if (addr >= blockStart && addr <= blockEnd)
                {
                    if (--addressCounts[addr] < 1)
                    {
                        if (blockSize > 1)
                        {
                            if (addr == blockStart)
                            {
                                update = true;
                                uniqueMemoryAddresses[i].first++;
                            }
                            else if (addr == blockEnd)
                            {
                                update = true;
                                uniqueMemoryAddresses[i].second--;
                            }
                        }
                        else
                        {
                            update = true;
                            uniqueMemoryAddresses.remove(i);
                        }
                        addressCounts.remove(addr);
                    }

                    //qDebug() << "ADDR:" << addr << "COUNT:" << addressCounts[addr];
                    break;
                }

                ++i;
            }
        }
    }
    return update;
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

    if(mem_richpresence != nullptr)
    {
        std::array<char, 256> output{};
        int new_state = rc_evaluate_richpresence(&mem_richpresence->richpresence, output.data(), output.size(), peek, &mem, nullptr);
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
    //qDebug() << "DATA SIZE:" << data.size();
    //qDebug() << data.toHex(' ');

    //bool update = false;
    while(frames-- > 0)
    {
        QList<unsigned int> ids;
        for (auto it = achievementTriggers.begin(); it != achievementTriggers.end();)
        {
            auto* entry = it.value();
            if (!entry)
            {
                it = achievementTriggers.erase(it);
                continue;
            }

            rc_trigger_t* trigger = &entry->trigger;

            int old_state = trigger->state;
            uint32_t old_measured_value = trigger->measured_value;
            //trigger->state = RC_TRIGGER_STATE_ACTIVE;
            int new_state = rc_evaluate_trigger(trigger, peek, &mem, nullptr);
            //rc_test_trigger(trigger, peek, &mem, nullptr);
            //int new_state = trigger->state;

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
            {
                ++it;
                continue;
            }

            if (old_state == RC_TRIGGER_STATE_PRIMED)
            {
                setAchievementInfo(it.key(), Primed, false);
            }

            switch (new_state)
            {
            case RC_TRIGGER_STATE_TRIGGERED: {
                raclient->awardAchievement(it.key(), QDateTime::currentDateTime());
                //update = true;
                ids.append(it.key());
                break;
            }
            case RC_TRIGGER_STATE_PRIMED:
                setAchievementInfo(it.key(), Primed, true);
                break;

            default:
                break;
            }
            ++it;
        }

        for (auto id : ids)
        {
            /*if(customFirmware)
                update |= decrementAddressCounts(achievementTriggers[id]->memrefs);
            else
                update = true;*/
            free(achievementTriggers[id]);
            achievementTriggers.remove(id);
        }
    }

    return achievementTriggers.empty();
}

void MemoryReader::resetRuntimeData()
{
    for (auto it = achievementTriggers.begin(); it != achievementTriggers.end();)
    {
        auto* entry = it.value();
        if(!entry)
        {
            it = achievementTriggers.erase(it);
            continue;
        }
        rc_trigger_t* trigger = &entry->trigger;
        rc_reset_trigger(trigger);
        ++it;
    }

    if(mem_richpresence != nullptr)
    {
        rc_reset_richpresence(&mem_richpresence->richpresence);
    }
}
