#ifndef __CAT_H
#define __CAT_H

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

#include "trx.h"

/* ---------------------------------------------------------------------- */

extern BOOL cat_freqdlg();
extern void cat_update_menu(HMENU hMenu);

/// Load all presets from registry.
/// If the registry is empty, add default values
extern void cat_load();
/// Set default macros
extern void cat_load_defaults();
/// Store presets in the registry
extern void cat_store();

#define NUMPRESETS 10

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __CAT_H */
