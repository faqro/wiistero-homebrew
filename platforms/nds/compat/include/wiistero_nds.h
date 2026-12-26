/* Nintendo DS settings of the Wiistero platform module. */
#ifndef WIISTERO_NDS_H
#define WIISTERO_NDS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Wiistero replaces libnds's usleep() (which spins until its deadline) with one that blocks on a hardware timer, so that
 * the ARM9 can halt while the network threads sleep. It takes timer 1 while something sleeps (Maxmod's streams use timer 0,
 * the system counter timer 2 and dswifi timer 3). A game that needs timer 1 can pick another one, or -1 for none, which
 * makes usleep() spin again. If the chosen timer is already running when sleeping starts, usleep() spins too.
 * Call before starting Wiistero. Returns 0, or -1 if the timer is invalid or something is sleeping. */
int wiistero_nds_set_sleep_timer(int timer);

#ifdef __cplusplus
}
#endif

#endif
