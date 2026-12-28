#pragma once
#include <stdint.h>
#include <string.h>

// What FlashJournal's spare places look like from outside (lou-25, NRF-STORE-5). `secret` is eight
// words only this chip has; H is SHA256, a parameter so that tests can run it on the computer.

// The page's checksum in the log. With the secret in it: a plain one would let somebody who has the log
// test guesses of a short password in the page.
template <class H>
uint32_t flashJournalSum(const uint32_t secret[8], uint32_t page, const uint8_t* data, uint32_t len) {
  uint32_t sum;
  H h;
  h.update(secret, 32);
  h.update(&page, sizeof(page));
  h.update(data, len);
  h.finalize(&sum, sizeof(sum));
  return sum;
}

// Turns the page into what may be seen, and back.
template <class H>
void flashJournalMask(const uint32_t secret[8], uint32_t page, uint32_t sum, uint8_t* data, uint32_t len) {
  uint8_t key[32];
  for (uint32_t at = 0; at < len; at += sizeof(key)) {
    const uint32_t where[3] = { page, sum, at };
    H h;
    h.update(where, sizeof(where));
    h.update(secret, 32);
    h.finalize(key, sizeof(key));
    for (uint32_t i = 0; i < sizeof(key) && at + i < len; i++) data[at + i] ^= key[i];
  }
  memset(key, 0, sizeof(key));
}
