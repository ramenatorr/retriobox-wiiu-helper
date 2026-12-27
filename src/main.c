/* retriobox-wiiu: the Retriobox brain's helper on the Wii U. Sent over the Aroma wiiload plugin each
 * time; it reads install/.retrobox/command.json, does that one job, writes
 * install/.retrobox/status.json and hands over to the Wii U Menu, a game, or
 * power off. Nothing is drawn and nothing waits for the GamePad. */
#include <coreinit/systeminfo.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <coreinit/title.h>
#include <sysapp/launch.h>
#include <whb/log.h>
#include <whb/log_cafe.h>
#include <whb/log_udp.h>

#include "ops.h"
#include "report.h"
#include "sys.h"

/* If ProcUI has not been told to exit this long after the hand-over, ask for
 * the Wii U Menu once more. Never after a shutdown: a SYSLaunchMenu while the
 * console powers down can bring the Menu back, and the brain would read the
 * Wii U as up and press its power button. */
#define HANDOVER_DEADLINE_MS 15000

/* While it waits for ProcUI to exit the app writes no status, so it tells the
 * brain it is still there this often (the brain's silence rule). */
#define ALIVE_EVERY_MS 1000

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    WHBLogCafeInit();
    WHBLogUdpInit();
    /* Nobody is at the GamePad; the HOME menu must not open over a job.
     * Before ProcUIInitEx, as the system requires. */
    OSEnableHomeButtonMenu(FALSE);
    proc_init();
    uint64_t tid = OSGetTitleID();
    WHBLogPrintf("retriobox: running as title %08X%08X", (unsigned)(tid >> 32), (unsigned)tid);

    OpsExit ex = ops_run();
    if (ex.action != OPS_EXIT_NONE) {
        WHBLogPrintf("retriobox: hand-over action %d", (int)ex.action);
        ops_hand_over(ex);

        /* The hand-over asks ProcUI to exit; keep pumping it until it does. */
        OSTime start = OSGetSystemTime();
        OSTime alive = start;
        bool again = false;
        while (proc_running()) {
            OSTime now = OSGetSystemTime();
            if (OSTicksToMilliseconds(now - alive) >= ALIVE_EVERY_MS) {
                report_alive(ops_job_id());
                alive = now;
            }
            if (!again && ex.action != OPS_EXIT_SHUTDOWN &&
                OSTicksToMilliseconds(now - start) > HANDOVER_DEADLINE_MS) {
                WHBLogPrintf("retriobox: no exit %d ms after the hand-over; SYSLaunchMenu again",
                             HANDOVER_DEADLINE_MS);
                SYSLaunchMenu();
                again = true;
            }
            OSSleepTicks(OSMillisecondsToTicks(10));
        }
        WHBLogPrintf("retriobox: ProcUI exited %d ms after the hand-over%s",
                     (int)OSTicksToMilliseconds(OSGetSystemTime() - start), again ? " (asked twice)" : "");
    }
    /* else: ProcUI was shut down during the job (the system asked to exit). */

    /* ProcUI has exited: the brain may use the card again once this arrives.
     * Nothing is sent if the command named no report address. */
    report_exited(ops_job_id());
    report_close();

    WHBLogUdpDeinit();
    WHBLogCafeDeinit();
    /* No WHBProcShutdown: depending on the title ID it can SYSRelaunchTitle()
     * (sys.c, ProcUI). Not the cause of the freeze described in README.md. */
    return 0;
}
