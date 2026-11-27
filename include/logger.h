#ifndef LOGGER_H
#define LOGGER_H
int logger_open(const char *path);
void log_event(const char *format, ...);
void logger_close(void);
#endif
