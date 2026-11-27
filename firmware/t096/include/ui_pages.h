/* Shared UI command/render page count. */
#ifndef R2_UI_PAGES_H
#define R2_UI_PAGES_H
#define R2_UI_SYSTEM_PAGE 3u
#define R2_UI_SHADOW_PAGE 4u
#define R2_UI_RF_INTERVAL_MS 60u
#define R2_UI_PRECISION_PAGE 2u
#ifdef R2_DC_PROFILE
#define R2_UI_PAGES 4
#elif defined(R2_LORA)
#define R2_UI_LORA_PAGE 5u
#define R2_UI_PAGES 6
#else
#define R2_UI_PAGES 5
#endif
#endif
