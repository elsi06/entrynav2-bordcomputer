// Places the panel's surface on the iDrive's full-screen layer through the car's LayerManagerControl tool.
// Rules: the screen's layer order is never touched; only our surface is added to or removed from the layer's render
// order, every other surface kept in place. With genivi-flip-renderorder = 1 (the car's compositor setting) the first
// entry of a layer is on top, otherwise the last one.
#ifndef BC_ILM_H
#define BC_ILM_H

#include <stddef.h>
#include <stdint.h>

#define BC_LAYER 0x80000000u
#define BC_SURFACE 0x7eb0c001u

// Puts the surface above the layer's other surfaces at x, y with size w x h. Returns 1 on success.
int bc_ilm_place(uint32_t surface, uint32_t layer, int x, int y, int w, int h);
int bc_ilm_visible(uint32_t surface, int visible);
// Takes the surface out of the layer's render order again.
int bc_ilm_remove(uint32_t surface, uint32_t layer);

// ---- exposed for the tests ------------------------------------------------------------------------------------------
// The ids after "render order:" in the tool's output ("<decimal>(0x<hex>), ..."). Returns the count, -1 if absent.
int bc_ilm_parse_order(const char* text, uint32_t* out, int cap);
// genivi-flip-renderorder from compositor.conf text: 1, 0, or -1 when repeated or unreadable.
int bc_ilm_parse_flip(const char* conf);

#endif
