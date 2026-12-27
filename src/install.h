/* The ops that work on sd:/install/ and the USB drive: dryrun, install,
 * uninstall. Wii U only. Each fills `st` (state, error, titles, usb_free);
 * the caller writes the final status. */
#pragma once
#include "command.h"
#include "status.h"

/* MCP_InstallGetInfo per folder in install order; installs nothing, no
 * patches. Mislabelled folders and a title.tmd for another title are
 * reported failed. */
void op_dryrun(Status *st);

/* Installs every folder in install order to USB with the signature patches
 * on. `blocked` (non-NULL) is why it may not run
 * (patches an earlier run left on that could not be undone): failed at once. */
void op_install(Status *st, const char *blocked);

/* Uninstalls each listed title ID from USB: updates and DLC first, then
 * bases. An ID not on USB is skipped; nothing not listed is touched. */
void op_uninstall(const Command *cmd, Status *st);
