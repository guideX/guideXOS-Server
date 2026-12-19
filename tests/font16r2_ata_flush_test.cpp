#include "kernel/ata_flush_contract.h"
#include <iostream>
#include <vector>

using namespace kernel;
static int checks = 0, failures = 0;
static void check(bool value, const char* name) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL " << name << "\n"; }
}
struct Port {
    std::vector<uint8_t> states;
    unsigned pos = 0, commands = 0, selects = 0, errors = 0, settles = 0;
    uint8_t opcode = 0;
    bool master = false;
    uint8_t status() { return states[pos < states.size() ? pos++ : states.size()-1]; }
    uint8_t error() { ++errors; return 0x04; }
    void select(bool m) { ++selects; master = m; }
    void settle() { ++settles; }
    void command(uint8_t c) { ++commands; opcode = c; }
};
static block::Status run(Port& p, uint16_t caps, uint8_t& st, uint8_t& err) {
    return ata::flush_pio(p, false, caps, st, err);
}
int main() {
    uint8_t st = 0, err = 0;
    auto writePoll = [](Port& p, bool data) {
        return ata::poll_pio_write([&p]() { return p.status(); }, data);
    };
    Port writeData{{0xA1,0x48}};
    check(writePoll(writeData, true) == block::BLOCK_OK, "write data waits for BSY");
    Port writeDone{{0x48,0x80,0x40}};
    check(writePoll(writeDone, false) == block::BLOCK_OK, "write completion");
    Port writeErr{{0x41}};
    check(writePoll(writeErr, false) == block::BLOCK_ERR_IO, "write ERR");
    Port writeFault{{0x60}};
    check(writePoll(writeFault, false) == block::BLOCK_ERR_IO, "write DF");
    Port writeGone{{0x00}};
    check(writePoll(writeGone, false) == block::BLOCK_ERR_NOT_READY, "write device vanished");
    Port writeAmbiguous{{0x10}};
    check(writePoll(writeAmbiguous, false) == block::BLOCK_ERR_NOT_READY, "write ambiguous");
    Port writeTimeout{{0x80}};
    check(writePoll(writeTimeout, false) == block::BLOCK_ERR_TIMEOUT, "write timeout");
    Port good{{0x40,0x40,0x40}};
    check(run(good, 0x7000, st, err) == block::BLOCK_OK, "success");
    check(good.selects == 1 && !good.master && good.commands == 1 &&
          good.opcode == 0xEA && good.settles == 2, "select exact device and issue one extended command");
    Port busy{{0x80,0x40,0x80,0x40,0xA1,0x80,0x40}};
    check(run(busy, 0x5000, st, err) == block::BLOCK_OK && busy.opcode == 0xE7,
          "busy ignores invalid status bits and completes legacy command");
    Port error{{0x40,0x40,0x41}};
    check(run(error, 0x7000, st, err) == block::BLOCK_ERR_IO && st == 0x41 &&
          err == 4 && error.errors == 1 && error.commands == 1, "ERR and error register");
    Port fault{{0x40,0x40,0x60}};
    check(run(fault, 0x7000, st, err) == block::BLOCK_ERR_IO && fault.errors == 0, "DF");
    Port timeout{{0x40,0x40,0x80}};
    check(run(timeout, 0x7000, st, err) == block::BLOCK_ERR_TIMEOUT &&
          timeout.commands == 1 && timeout.pos <= 500003, "bounded timeout without replay");
    Port absent{{0xFF,0xFF}};
    check(run(absent, 0x7000, st, err) == block::BLOCK_ERR_NOT_READY &&
          absent.selects == 1 && absent.commands == 0, "unavailable target");
    Port sibling{{0xFF,0x40,0x40}};
    check(run(sibling, 0x7000, st, err) == block::BLOCK_OK, "absent previously selected sibling");
    Port unsupported{{0x40}};
    check(run(unsupported, 0x4000, st, err) == block::BLOCK_ERR_UNSUPPORTED &&
          unsupported.commands == 0 && unsupported.selects == 0, "unsupported command");
    check(run(unsupported, 0xF000, st, err) == block::BLOCK_ERR_UNSUPPORTED, "invalid identify word");
    Port prior{{0x40,0x41}};
    check(run(prior, 0x7000, st, err) == block::BLOCK_ERR_IO && prior.commands == 0,
          "prior selected-device error prevents command");
    Port drq{{0x40,0x40,0x48}};
    check(run(drq, 0x7000, st, err) == block::BLOCK_ERR_IO, "unexpected data phase");
    Port ambiguous{{0x40,0x40,0x10}};
    check(run(ambiguous, 0x7000, st, err) == block::BLOCK_ERR_NOT_READY, "ambiguous completion");
    Port channelBusy{{0x80}};
    check(run(channelBusy, 0x7000, st, err) == block::BLOCK_ERR_TIMEOUT &&
          channelBusy.selects == 0 && channelBusy.commands == 0, "busy channel no selection");
    std::cout << "ATA flush checks: " << checks-failures << "/" << checks << "\n";
    return failures != 0;
}
