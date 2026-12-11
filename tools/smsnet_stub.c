int smsnet_on;
void smsnet_init(const char *s, int h){(void)s;(void)h;}
void smsnet_frame(void){}
unsigned char smsnet_read(void){ return 0x7F; }
void smsnet_write(unsigned char d, unsigned char m){(void)d;(void)m;}
void smsnet_bye(void){}
