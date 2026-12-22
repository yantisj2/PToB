/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "runtime.h"
struct r2_identity;
struct r2_enrollment;
extern struct ps_runtime r2_runtime;
const char *r2_runtime_silicon(void);
enum ps_state r2_mesh_load(struct r2_identity *,struct ps_store *);
void r2_setup(const struct r2_identity *,const struct ps_store *,enum ps_state) __attribute__((noreturn));
uint8_t *r2_setup_buffer(void);
int r2_setup_screen(const char *,const char *,const char *);
int r2_setup_button_init(void);
uint32_t r2_setup_link(void);
struct r2_command;
bool r2_setup_get(struct r2_command *);
const struct r2_enrollment *r2_runtime_config(void);
