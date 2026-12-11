/* nplink.h - gpgx_link.patch's port B hooks, here pointing at the Master System adapter (smsadapter.c). */
#ifndef NPLINK_H
#define NPLINK_H
#include "smsadapter.h"
#define nplink_read smsad_read
#define nplink_write smsad_write
#endif
