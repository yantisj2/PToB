/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { UC6580_SYSTEMS, UC6580_NAV, UC6580_GGA, UC6580_RMC, UC6580_PPS, UC6580_GSA, UC6580_DONE };
enum uc6580_sample { UC6580_SAMPLE_NONE, UC6580_SAMPLE_GGA, UC6580_SAMPLE_GSA,
  UC6580_SAMPLE_RMC, UC6580_SAMPLE_GSV, UC6580_SAMPLE_ANY };
enum uc6580_sample uc6580_sample_kind(const char *tag);

struct uc6580_setup {
  int64_t next_at;
  uint32_t systems;
  int16_t pps_delay[3];
  uint8_t step, phase, verified, failed, pps_flag;
};

/* At most one correction and readback per setting, with no persistent save. */
size_t uc6580_setup_next(struct uc6580_setup *s, int64_t now, char *out, size_t size);
void uc6580_setup_observe(struct uc6580_setup *s, int64_t at, const char *line);

/* Runtime lock-point selection is independent of startup and PPS setup. */
enum { UC_MODEL_UNKNOWN, UC_PORTABLE, UC_STATIC };
struct uc6580_dynamic {
  int64_t due;
  uint16_t threshold;
  uint8_t wanted, observed, phase, failures;
  bool static_possible;
};
size_t uc6580_dynamic_next(struct uc6580_dynamic *d,int64_t now,bool stationary,char *out,size_t size);
void uc6580_dynamic_observe(struct uc6580_dynamic *d,int64_t at,const char *line);
