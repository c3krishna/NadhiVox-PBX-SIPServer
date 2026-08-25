#ifndef POSTGRES_EXT_H
#define POSTGRES_EXT_H
#include <stdint.h>
typedef unsigned int Oid;
#define InvalidOid ((Oid) 0)
#define PG_DIAG_SEVERITY 'S'
#define PG_DIAG_MESSAGE_PRIMARY 'M'
#endif
