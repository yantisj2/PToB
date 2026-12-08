# RC7 relay depth extension

The RC7 version 7/profile 5 timing record stays at 190 bytes. RC1 and RC2
retain coarse revision 8 and the existing path MAC encoding. RC3 and RC4
use coarse revision 9 and the `RC7PATH4` path MAC domain. The path MAC
covers the source epoch, publisher depth and five canonical 28-byte node
records. Unused nodes and each node's final two bytes are zero. A node binds
identity, boot, train, capture epoch, phase and role.

- The 148-byte revision 9 advertising capability uses the revision 8
  projected header through byte 43. The root record begins at 44, publisher
  at 72, path MAC at 100 and 12 reserved zero bytes at 116. TZ begins at
  128 and the `PTOBTZC9` MAC begins at 132.
- The 216-byte revision 9 connected capability carries the first three
  node records at 112 and distributes the final 56 bytes across the
  otherwise zero ranges starting at 24, 40 and 84, with lengths 8, 32 and 16.
  The request and response carry the admitted path MAC at 112 and zeros
  through 195. TZ begins at 196 and the `PTOBTZR9` MAC begins at 200.
  A READY response uses the exact path offered in that ACL exchange.
  A changed path requires a fresh exchange. PENDING gives no timing.
- Phase positions are 0, 15.625, 31.25 and 46.875 ms within the existing
  62.5 ms frame. Phase zero is reserved for the root. At RC3 and RC4, a
  relay can wrap to an earlier numbered phase. The parent phase is
  excluded, and repeated device identities are invalid. An RC4 parent
  grants receiver service with no fifth relay.

New W12 and T096 RC1 publishers select phase 1 or 2 so a subsequent RC2
can extend the path. If both phases are heard, the local survey prefers the
weaker observed contender. Phase 3 from an existing RC1 publisher remains
valid for receive-only timing under the original RC2 ordering rule.

The T096 dynamic RC7 service holds its last corrected map for up to 750 ms
at RC3 and RC4. An extending relay uses its own admitted depth. A
receive-only endpoint uses its publisher’s depth. The local hold is 500 ms
at shallower depths. A fresh same-path admission does not restart this
timer. Downstream timing still requires a live session and signed source.

These layouts establish interoperability in the host tests. RF occupancy,
corrected delivery at depth, and physical timing require separate evidence.
