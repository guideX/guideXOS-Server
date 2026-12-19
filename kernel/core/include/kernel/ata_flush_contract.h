#ifndef KERNEL_ATA_FLUSH_CONTRACT_H
#define KERNEL_ATA_FLUSH_CONTRACT_H

#include "kernel/block_device.h"

namespace kernel { namespace ata {

// Poll the PIO write data and completion phases. Other status bits are
// meaningful only after BSY clears. Never accept a vanished device.
template<class StatusReader>
block::Status poll_pio_write(StatusReader readStatus, bool dataPhase)
{
    for (uint32_t i = 0; i < 500000u; ++i) {
        const uint8_t status = readStatus();
        if (status == 0 || status == 0xFF) return block::BLOCK_ERR_NOT_READY;
        if (status & 0x80u) continue;
        if (status & (0x01u | 0x20u)) return block::BLOCK_ERR_IO;
        if (!(status & 0x40u)) return block::BLOCK_ERR_NOT_READY;
        if (((status & 0x08u) != 0) == dataPhase) return block::BLOCK_OK;
    }
    return block::BLOCK_ERR_TIMEOUT;
}

// PIO non-data command completion. BSY makes the other status bits invalid.
// The I/O adapter supplies status(), error(), select() and command().
template<class Port>
block::Status flush_pio(Port& port, bool master, uint16_t commandSet,
                        uint8_t& lastStatus, uint8_t& lastError)
{
    const uint32_t limit = 500000;
    lastStatus = 0;
    lastError = 0;
    if ((commandSet & 0xC000u) != 0x4000u || !(commandSet & 0x1000u))
        return block::BLOCK_ERR_UNSUPPORTED;

    // Do not select a different device while the channel is busy or in DRQ.
    uint32_t i = 0;
    for (; i < limit; ++i) {
        lastStatus = port.status();
        // The previously selected sibling may be absent after probing.
        if (lastStatus == 0 || lastStatus == 0xFF) break;
        if (!(lastStatus & 0x80u)) break;
    }
    if (i == limit) return block::BLOCK_ERR_TIMEOUT;
    if (lastStatus != 0xFF && (lastStatus & 0x08u)) return block::BLOCK_ERR_IO;
    port.select(master);
    port.settle();
    for (i = 0; i < limit; ++i) {
        lastStatus = port.status();
        if (lastStatus == 0 || lastStatus == 0xFF) return block::BLOCK_ERR_NOT_READY;
        if (lastStatus & 0x80u) continue;
        if (lastStatus & 0x01u) lastError = port.error();
        if (lastStatus & (0x01u | 0x20u | 0x08u)) return block::BLOCK_ERR_IO;
        if (!(lastStatus & 0x40u)) return block::BLOCK_ERR_NOT_READY;
        break;
    }
    if (i == limit) return block::BLOCK_ERR_TIMEOUT;

    port.command((commandSet & 0x2000u) ? 0xEAu : 0xE7u);
    port.settle();
    for (i = 0; i < limit; ++i) {
        lastStatus = port.status();
        if (lastStatus == 0 || lastStatus == 0xFF) return block::BLOCK_ERR_NOT_READY;
        if (lastStatus & 0x80u) continue;
        if (lastStatus & 0x01u) lastError = port.error();
        if (lastStatus & (0x01u | 0x20u | 0x08u)) return block::BLOCK_ERR_IO;
        if (!(lastStatus & 0x40u)) return block::BLOCK_ERR_NOT_READY;
        return block::BLOCK_OK;
    }
    return block::BLOCK_ERR_TIMEOUT;
}

} }
#endif
