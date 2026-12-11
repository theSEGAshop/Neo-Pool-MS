#ifndef NPLINK_H
#define NPLINK_H
unsigned char smsnet_read(void);
void smsnet_write(unsigned char data, unsigned char mask);
#define nplink_read smsnet_read
#define nplink_write smsnet_write
#endif
