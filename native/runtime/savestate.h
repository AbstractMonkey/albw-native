/* Save states (savestate.c, native/SAVESTATES.md): API for the frontend. */
#ifndef ALBW_SAVESTATE_H
#define ALBW_SAVESTATE_H
#include <stddef.h>
#include <stdint.h>

#define SS_SLOTS 10
enum { SS_SAVE = 1, SS_LOAD = 2 };

/* queue a save / load of slot 0..SS_SLOTS-1: it runs at the next frame end */
void albw_ss_request(int op, int slot);
/* main game thread, start of plat_end_frame: runs a queued request */
void albw_ss_frame_point(void);
/* slot 0..SS_SLOTS-1: 1 = holds a state, saved at *when (seconds since 1970), *older: by another build; 0 = empty;
 * -1 = the folder's name is too long. The menu writes the answer in its own language */
int albw_ss_slot_when(int slot, int64_t *when, int *older);
/* the same in English, for logs and tests: "2026-12-22 14:05 (older build)" / "empty"; returns 1 if the slot holds a state */
int albw_ss_slot_info(int slot, char *buf, size_t n);
/* the file of slot 0..SS_SLOTS-1 (ALBW_STATE_DIR or the data dir); 0 = ok, -1 = bad slot / too long */
int albw_ss_slot_path(int slot, char *buf, size_t n);
/* the outcome of the last request ("Saved state 1 (95 MB)", "Cannot load ...") */
const char *albw_ss_note(void);
/* monotonically incremented each time albw_ss_note() is updated */
uint32_t albw_ss_note_seq(void);
/* the same outcome for the menu, which says it in its own language: what happened, the slot (0..SS_SLOTS-1) and why a
 * request failed, in English (after a save: the state's size, "95 MB"). The text is replaced by the next request */
enum { SS_NOTE_NONE, SS_NOTE_SAVED, SS_NOTE_SAVED_RUN /* loads in this run only */, SS_NOTE_LOADED, SS_NOTE_SAVE_FAILED,
       SS_NOTE_LOAD_EMPTY /* no state in the slot */, SS_NOTE_LOAD_FAILED, SS_NOTE_UNAVAILABLE,
       SS_NOTE_SAVE_NOT_NOW, SS_NOTE_LOAD_NOT_NOW /* the game's threads did not stop in time: trying again can help */,
       SS_NOTE_SAVE_REFUSED /* a save is not possible in this run ("Cannot save state 1: ...") */ };
int albw_ss_note_kind(int *slot, const char **reason);
#endif
