#pragma once
#include <stdint.h>

// Where the firmware tells SecondCopy.h what happens to the key and the settings (lou-25, NRF-STORE-2). They do
// nothing on other chips. IdentityStore calls the first three, for every role. A format of the storage and its opening at the start are caught by the linker instead.
#if defined(NRF52840_XXAA) && defined(LOU_FLASH_JOURNAL) && defined(LOU_SECOND_COPY)

void secondCopyBeforeKeySave();          // the key file is about to be removed and made anew
void secondCopyFollow();                 // key and settings are in the storage: the copy follows them
bool secondCopyKey(uint8_t key[96]);     // the storage takes no key: the copy's, private half first
void secondCopyKeepThroughFormat();      // the next format saves the same key again

#else

inline void secondCopyBeforeKeySave() {}
inline void secondCopyFollow() {}
inline bool secondCopyKey(uint8_t*) { return false; }
inline void secondCopyKeepThroughFormat() {}

#endif
