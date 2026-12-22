/* SPDX-License-Identifier: Apache-2.0 */
#include "precision_codec.h"

/* Shared timing model, independent of the GR3 wire layout. */
_Static_assert(R2_PRECISION_INTERVAL_NS == 62500000, "precision cadence");
