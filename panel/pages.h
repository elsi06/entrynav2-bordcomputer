// Pages and screen geometry, shared by the panel and the iDrive plugin.
#ifndef BC_PAGES_H
#define BC_PAGES_H

enum { PAGE_OVERVIEW, PAGE_ENERGY, PAGE_TRIP, PAGE_DRIVE, PAGE_COUNT };

// Where the surfaces go on the 1280 x 480 screen: the panel right of the iDrive list, the live view below the
// iDrive title bar.
#define BC_PANEL_X 808
#define BC_PANEL_Y 64
#define BC_PANEL_W 452
#define BC_PANEL_H 404
#define BC_FULL_X 0
#define BC_FULL_Y 58
#define BC_FULL_W 1280
#define BC_FULL_H 422

#endif
