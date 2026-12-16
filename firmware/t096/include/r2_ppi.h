/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis
 * nRF52840 PPI adapter for nrfx 4. Keep the shared Zephyr GPPI allocator
 * (including controller reservations) and the existing direct hardware paths.
 */
#pragma once
#if !defined(__ZEPHYR__) || defined(CONFIG_NRFX_PPI)
#include <nrfx_ppi.h>
#else
#include <errno.h>
#include <hal/nrf_ppi.h>
#include <helpers/nrfx_gppi.h>
#include <zephyr/drivers/gpio/gpio_nrf.h>
#include <zephyr/sys/util.h>
#define NRFX_SUCCESS 0
static inline int nrfx_ppi_channel_alloc(nrf_ppi_channel_t *ch)
{
 int n=nrfx_gppi_channel_alloc(0);
 if(n<0)return n;
 *ch=(nrf_ppi_channel_t)n;
 return 0;
}
static inline bool r2_ppi_valid(nrf_ppi_channel_t ch)
{
 return (unsigned)ch<PPI_CH_NUM && !(NRFX_PPI_CHANNELS_USED & BIT(ch));
}
static inline int nrfx_ppi_channel_disable(nrf_ppi_channel_t ch)
{
 if(!r2_ppi_valid(ch))return -EINVAL;
 nrf_ppi_channel_disable(NRF_PPI,ch);
 return 0;
}
static inline int nrfx_ppi_channel_enable(nrf_ppi_channel_t ch)
{
 if(!r2_ppi_valid(ch))return -EINVAL;
 nrf_ppi_channel_enable(NRF_PPI,ch);
 return 0;
}
static inline int nrfx_ppi_channel_free(nrf_ppi_channel_t ch)
{
 if(nrfx_ppi_channel_disable(ch))return -EINVAL;
 nrf_ppi_fork_endpoint_setup(NRF_PPI,ch,0);
 nrfx_gppi_channel_free(0,ch);
 return 0;
}
static inline int nrfx_ppi_channel_assign(nrf_ppi_channel_t ch,uint32_t event,uint32_t task)
{
 if(!r2_ppi_valid(ch)||!event||!task)return -EINVAL;
 nrf_ppi_channel_endpoint_setup(NRF_PPI,ch,event,task);
 return 0;
}
static inline int nrfx_ppi_channel_fork_assign(nrf_ppi_channel_t ch,uint32_t task)
{
 if(!r2_ppi_valid(ch))return -EINVAL;
 nrf_ppi_fork_endpoint_setup(NRF_PPI,ch,task);
 return 0;
}
static inline int nrfx_ppi_group_alloc(nrf_ppi_channel_group_t *group)
{
 nrfx_gppi_group_handle_t n;
 int err=nrfx_gppi_group_alloc(0,&n);
 if(!err)*group=(nrf_ppi_channel_group_t)n;
 return err;
}
static inline bool r2_ppi_group_valid(nrf_ppi_channel_group_t g)
{
 return (unsigned)g<PPI_GROUP_NUM && !(NRFX_PPI_GROUPS_USED & BIT(g));
}
static inline int nrfx_ppi_group_free(nrf_ppi_channel_group_t g)
{
 if(!r2_ppi_group_valid(g))return -EINVAL;
 nrfx_gppi_group_free(g);
 return 0;
}
static inline int nrfx_ppi_group_clear(nrf_ppi_channel_group_t g)
{
 if(!r2_ppi_group_valid(g))return -EINVAL;
 nrf_ppi_group_clear(NRF_PPI,g);
 return 0;
}
static inline int nrfx_ppi_group_disable(nrf_ppi_channel_group_t g)
{
 if(!r2_ppi_group_valid(g))return -EINVAL;
 nrf_ppi_group_disable(NRF_PPI,g);
 return 0;
}
static inline int nrfx_ppi_channel_include_in_group(nrf_ppi_channel_t ch,nrf_ppi_channel_group_t g)
{
 if(!r2_ppi_valid(ch)||!r2_ppi_group_valid(g))return -EINVAL;
 nrf_ppi_channels_include_in_group(NRF_PPI,BIT(ch),g);
 return 0;
}
#define nrfx_ppi_task_address_get(task) nrf_ppi_task_address_get(NRF_PPI,(task))
#endif
