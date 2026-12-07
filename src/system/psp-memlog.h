/*
 * PSP runtime memory usage logger, configured via psp_memlog.ini in the game folder.
 */
#ifndef PSP_MEMLOG_H
#define PSP_MEMLOG_H

void pspMemLogInit(const char *gameTitle);
void pspMemLogSample(const char *tag, int frame, double fps);
void pspMemLogTick(int frame, double fps);
void pspMemLogTerm();

#endif /* PSP_MEMLOG_H */
