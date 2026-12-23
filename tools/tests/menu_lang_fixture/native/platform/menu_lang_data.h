/* Made by "tools/gen_menu_lang.py update" from the texts marked in native/platform/ and translations/menu/: do not
 * edit. Offsets, not pointers, so that nothing is relocated at load; 0 = not translated. */
#include <stdint.h>

#define MENU_LANG_TEXTS 19

static const char menu_lang_keys[] =   /* sorted by strcmp */
    "Brightness of the picture (50% to 150%).\0"
    "Cannot save: %s\0"
    "Controller\0"
    "Copy the files to Android/data/x.y/files, then restart.\0"
    "Copy the files to the folder save-sets/, then restart.\0"
    "Display\0"
    "Enter Name\0"
    "File\0"
    "Lost on \"Reset\": are you sure?\0"
    "No sets in %s\0"
    "Off\0"
    "Picture\0"
    "Right/%s add\0"
    "Save state (F6)\0"
    "Screenshot\0"
    "Slot %d\0"
    "Zoom %d%% saved\0"
    "bug report\004Save\0"
    "show fps\004Title\0"
    "";
static const uint32_t menu_lang_key_at[MENU_LANG_TEXTS + 1] = {
    0, 41, 57, 68, 124, 179, 187, 198, 203, 234, 248, 252, 260, 273, 289, 300,
    308, 324, 340, 355
};

static const char menu_lang_text[] =
    "\0"
    /* fr */
    "Luminosité de l'image (de 50\302\240% à 150\302\240%).\0"
    "Impossible de sauvegarder\302\240: %s\0"
    "Manette\0"
    "Copiez les fichiers dans Android/data/x.y/files, puis redémarrez.\0"
    "Copiez les fichiers dans le dossier save-sets/, puis redémarrez.\0"
    "Graphismes\0"
    "Entrer le nom\0"
    "Jeu\0"
    "Perdu avec «\302\240Reset\302\240»\302\240: êtes-vous sûr\302\240?\0"
    "Aucun jeu dans %s\0"
    "Non\0"
    "Image\0"
    "Droite/%s ajouter\0"
    "Sauvegarder l'état (F6)\0"
    "Image\0"
    "Emplacement %d\0"
    "Zoom %d\302\240%% enregistré\0"
    "Créer\0"
    "Titre\0"
    /* it */
    "Luminosità dell'immagine (dal 50% al 150%).\0"
    "Impossibile salvare: %s\0"
    "Controller\0"
    "Copia i file in Android/data/x.y/files, poi riavvia.\0"
    "Copia i file nella cartella save-sets/, poi riavvia.\0"
    "Grafica\0"
    "Inserisci il nome\0"
    "Gioco\0"
    "Perso con \"Reset\": vuoi continuare?\0"
    "Nessun set in %s\0"
    "No\0"
    "Immagine\0"
    "Destra/%s aggiungi\0"
    "Salva stato (F6)\0"
    "Immagine\0"
    "Slot %d\0"
    "Zoom %d%% salvato\0"
    "Crea\0"
    "Titolo\0"
    "";
static const uint32_t menu_lang_text_at[ML_COUNT][MENU_LANG_TEXTS + 1] = {
    [ML_FR] = {1, 46, 78, 86, 153, 219, 230, 244, 248, 295, 313, 317, 323, 341, 366, 372,
        387, 411, 418, 0},
    [ML_IT] = {424, 469, 493, 504, 557, 610, 618, 636, 642, 678, 695, 698, 707, 726, 743, 752,
        760, 778, 783, 0},
    [ML_AUTO] = {0},
};
