// Numbers and short texts as the driver reads them, in German or English. Shared by the panel and the iDrive plugin.
#ifndef BC_TEXT_H
#define BC_TEXT_H

#include "model.h"

#ifdef __cplusplus
extern "C" {
#endif

// v with the given decimals, a thousands gap from 10 000 and the decimal mark of the language. "–" when !known.
void bc_fmt(char* out, int cap, double v, int decimals, int known, int german);
// German or English.
const char* bc_tr(const BcModel* m, const char* german, const char* english);
// The page's line in the iDrive list: its name and the value it leads with ("Energie & Laden · 78 %").
void bc_list_text(const BcModel* m, int page, double now, char* out, int cap);
// Unit of the average consumption: kWh/100 km for an electric car, l/100 km otherwise.
const char* bc_consumption_unit(const BcModel* m, double now);

#ifdef __cplusplus
}
#endif

#endif
