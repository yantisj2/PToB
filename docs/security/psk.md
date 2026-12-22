# Group PSK

[Deployment](../firmware-setup.md) covers USB setup and device-bound images.
Copyright (c) 2026 Jonathan Yantis. MIT.

G1 uses a random 32-byte group pre-shared key (PSK), a nonzero 64-bit group ID and
a nonzero 32-bit key epoch. Devices in one group need matching material. The
PSK authenticates protocol messages; it does not encrypt them. Anyone possessing
it can compute group MACs, including another member's claimed identity. Membership
alone neither grants GM authority nor establishes accurate UTC.

The [public interoperability profile](../../tools/ptobctl/README.md#public-membership-and-rotation)
deliberately shares its PSK with everyone. Anyone can impersonate a clock.
Changing the public epoch coordinates compatibility and cannot revoke access
or protect a private deployment. This PSK has no release signing authority.

Create a private group locally using OS randomness and share its enrollment material only
with intended members through a secure channel. Keep a private backup separate
from public source and support bundles. Never use an example/test key on a real
group or derive a key from a friendly name or device ID.

T096 and HT1 common images receive enrollment through a trusted
[P4 USB host](../../tools/ptobctl/README.md). W12 and N30 can preserve
existing P1 records. Device-bound images and generated headers contain
secrets. Keep them private. Stored keys are plaintext and remain exposed
to a compromised host or physical access.

Removing a name-map entry does not revoke a member. On loss or compromise,
replace the group key, advance the epoch, and reprovision every retained member;
exclude the removed member. P1 provides no seamless dual-key transition or
remote revocation. Coordinated reprovisioning can interrupt service. A lost PSK
cannot be recovered through the setup interface; use the private backup or
create a new group. Group/epoch status is non-secret; key bytes are never returned.
