#ifndef LOGGER_H
#define LOGGER_H

int logger_open(const char *path);
void log_event(const char *format, ...);
int logger_close(void);

#endif
