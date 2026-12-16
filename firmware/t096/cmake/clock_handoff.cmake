# nrfx now rejects masked HFCLK interrupts before dispatch. Pin that guard.
set(r2_clock_original "${NRFX_DIR}/drivers/src/nrfx_clock_hfclk.c")
file(SHA256 "${r2_clock_original}" r2_clock_sha)
if(NOT r2_clock_sha STREQUAL "334b49236c0687714dba92ce9babd3f14c7823004f3386bee1306e5429ffb982")
 message(FATAL_ERROR "Unexpected nrfx HFCLK driver, review masked-event handling")
endif()
