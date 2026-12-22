/* Shared UI command/render page count. */
#ifndef R2_UI_PAGES_H
#define R2_UI_PAGES_H
#define R2_UI_PRECISION_PAGE 2u
#ifdef R2_HT1
#define R2_UI_SHADOW_PAGE 3u
#define R2_UI_LORA_PAGE 4u
#define R2_UI_MINIMAP_PAGE 5u
#define R2_UI_SYSTEM_PAGE 6u
#define R2_UI_RF_INTERVAL_MS 250u
#define R2_UI_INSTRUMENT_PAGE 7u
#define R2_UI_PAGES 8
#else
#define R2_UI_SYSTEM_PAGE 3u
#define R2_UI_SHADOW_PAGE 4u
#define R2_UI_RF_INTERVAL_MS 60u
#ifdef R2_DC_PROFILE
#define R2_UI_PAGES 4
#elif defined(R2_LORA)
#define R2_UI_LORA_PAGE 5u
#define R2_UI_PAGES 6
#else
#define R2_UI_PAGES 5
#endif
#endif
static inline unsigned r2_ui_next_page(unsigned page)
{
#ifdef R2_HT1
 /* Keep the established USB page numbers. The button shows System before
  * the BLE Proximity / Minimap page. */
 if(page==R2_UI_LORA_PAGE)return R2_UI_SYSTEM_PAGE;
 if(page==R2_UI_SYSTEM_PAGE)return R2_UI_MINIMAP_PAGE;
 if(page==R2_UI_MINIMAP_PAGE)return R2_UI_INSTRUMENT_PAGE;
#endif
 return (page+1)%R2_UI_PAGES;
}
#endif
