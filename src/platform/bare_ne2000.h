#ifndef BARE_NE2000_H
#define BARE_NE2000_H

#include <cstdint>

bool BareNe2000Requested ();
bool BareNe2000NetworkInit ();
bool BareNe2000Active ();
const char *BareNe2000Status ();
bool BareNe2000Mac (uint8_t *mac);
void BareNe2000Send (const uint8_t *packet, unsigned length);
void BareNe2000Receive (void (*receive) (const uint8_t *, int));

#endif
