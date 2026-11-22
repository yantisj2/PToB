/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 * Offline host model of the RP1 PIO user interface used by reader.c.
 * Test scaffolding only: its request numbers are private to the model and it
 * replaces the reader's device, clock and sleep calls with virtual time.
 */
#ifndef PTOB_FAKE_PIO_H
#define PTOB_FAKE_PIO_H
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

typedef struct {uint32_t clkdiv,execctrl,shiftctrl,pinctrl;} rp1_pio_sm_config;
struct rp1_pio_add_program_args {uint16_t num_instrs,origin;uint16_t instrs[32];};
struct rp1_pio_sm_claim_args {uint16_t mask;};
struct rp1_pio_sm_init_args {uint16_t sm,initial_pc;rp1_pio_sm_config config;};
struct rp1_pio_sm_exec_args {uint16_t sm,instr;uint8_t blocking,rsvd;};
struct rp1_pio_sm_set_enabled_args {uint16_t mask;uint8_t enable,rsvd;};
struct rp1_pio_sm_enable_sync_args {uint16_t mask;};
struct rp1_pio_sm_put_args {uint16_t sm;uint8_t blocking,rsvd;uint32_t data;};
struct rp1_pio_sm_get_args {uint16_t sm;uint8_t blocking,rsvd;uint32_t data;};
struct rp1_pio_sm_fifo_state_args {uint16_t sm;uint8_t tx,rsvd;uint16_t level;uint8_t empty,full;};

enum {PIO_IOC_ADD_PROGRAM=1,PIO_IOC_SM_CLAIM,PIO_IOC_SM_INIT,PIO_IOC_SM_EXEC,PIO_IOC_SM_SET_ENABLED,
      PIO_IOC_SM_ENABLE_SYNC,PIO_IOC_SM_PUT,PIO_IOC_SM_GET,PIO_IOC_SM_FIFO_STATE};

int fake_open(const char *path);
int fake_close(int fd);
ssize_t fake_read(int fd,void *buffer,size_t size);
int fake_ioctl(int fd,int request,void *arg);
int fake_clock_gettime(clockid_t clock,struct timespec *out);
int fake_nanosleep(const struct timespec *request,struct timespec *remaining);
/* Direct host access to the query machine's FIFO registers. */
void fake_fifo_write(int sm,uint32_t value);
uint32_t fake_fifo_read(int sm);

#ifndef PTOB_FAKE_IMPL
#define open(path,...) fake_open(path)
#define close fake_close
#define read fake_read
#define ioctl fake_ioctl
#define clock_gettime fake_clock_gettime
#define nanosleep fake_nanosleep
#endif
#endif
