# Menu glossary: English to seven languages (146 terms)

For everyone who translates the port's menu, person or model. Read it with [STYLE-GUIDE.md](STYLE-GUIDE.md); the design is
[SPEC-menu-language.md](../../docs/specs/SPEC-menu-language.md).

One term, one word, everywhere in the menu. **The table gives the preferred word in its base form;** inflect it as the sentence
needs (case, number, gender, a verb's person, the Arabic article). Not allowed: another word for the same thing.

The mark after each word says how it was checked; a script looked every marked word up in its source on 2026-12-22.
**Nobody who speaks the languages natively has read this table yet.** If a word is wrong, change it here and in the `.po` file, and say why.

| Mark | Meaning | Trust |
|---|---|---|
| `R` | in the game's own text in that language (only single terms are quoted) | verified |
| `A` | in the Arabic translation this repo already ships (`native/arabic/recipes.bin`), compared without vowel marks | verified: a fan translation, but the one the player sees |
| `N` | in a Nintendo / iQue hardware manual. Portuguese is the **European** manual | verified (pt: check for Brazil) |
| `M` | in Microsoft's style guide for that language (key names) | verified |
| `E…` | an emulator translates the same English term this way: D Dolphin, P PPSSPP, Z Azahar, T RetroArch v1.19.1 | verified as in use, by volunteers |
| `e` | the words occur in an emulator's translation, but not as the answer to this term | weak |
| `o` | own knowledge | unverified: ask a reviewer about these first |

Lower or upper case is as a label would start; inside a sentence follow the style guide. The English column is what the menu shows:
no English label changes. Where it misleads, the note says what is meant.

**Values stand beside many labels,** so those in section 5 are chosen to need no agreement ("Oui", not "Activé" / "Activée").
Where a language has no such word, the text has a context (`msgctxt`) for each label: use the form that label needs. If you need
another context, ask for it instead of picking the form that is right most often.

## 1. The menu's own sections (context matters more than the English word)

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **File (section)** | Jeu `e` | Spiel `e` | Gioco `e` | Juego `e` | اللعبة `e` | Jogo `e` | 游戏 `e` | holds Resume, save states, save sets, language, reset, quit: translate as "Game", not as a computer file |
| **Display (section)** | Graphismes `EDPZ` | Grafik `EDPZ` | Grafica `EPZ` | Gráficos `EDPZ` | الرسومات `ED` | Gráficos `EDPZ` | 画面 `e` | picture settings; must differ from "Screens" |
| **Screens (section)** | Écrans `e` | Bildschirme `e` | Schermi `e` | Pantallas `e` | الشاشات `e` | Telas `e` | 屏幕 `e` | the two 3DS screens and their windows |
| **Controls (section)** | Commandes `EP` | Steuerung `ETZ` | Comandi `EZ` | Controles `EPTZ` | التحكم `EPT` | Controles `EPTZ` | 控制 `ETZ` | also holds volume |
| **Support (section)** | Assistance `e` | Support `o` | Supporto `ED` | Ayuda `ED` | الدعم `ED` | Suporte `ED` | 支持 `ED` | updates, logs, bug report, about |
| **Advanced (section)** | Avancé `EDZ` | Erweitert `ED` | Avanzate `EDZ` | Avanzado `ED` | متقدم `o` | Avançado `EDZ` | 高级 `ED` | Arabic: one word, because خيارات متقدمة is too wide for the tab |
| **Settings** | Paramètres `EP` | Einstellungen `EDPT` | Impostazioni `EDPT` | Ajustes `EDPT` | الإعدادات `EPT` | Configurações `EDPT` | 设置 `EDPT` |  |
| **Menu language** | Langue du menu `o` | Menüsprache `o` | Lingua del menu `o` | Idioma del menú `o` | لغة القائمة `o` | Idioma do menu `o` | 菜单语言 `o` | new setting (D1); the program adds "(Menu language)" behind it: do not type that |
| **Game language** | Langue du jeu `e` | Spielsprache `e` | Lingua del gioco `e` | Idioma del juego `e` | لغة اللعبة `e` | Idioma do jogo `e` | 游戏语言 `e` | existing row |
| **Language** | Langue `EDPTZ` | Sprache `EDPTZ` | Lingua `EDPTZ` | Idioma `EDPTZ` | اللغة `EDPT` | Idioma `EDPTZ` | 语言 `EDPTZ` |  |
| **Section (of this menu)** | section `o` | Bereich `o` | sezione `o` | sección `o` | القسم `o` | seção `o` | 分类 `o` | the name of the parts above, in legends and help |

## 2. Things in the game

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Items (the game's page)** | Inventaire `R` | Items `R` | Strumenti `R` | Inventario `R` | الأدوات `A` | Itens `e` | 道具 `e` | button on the 3DS bottom screen |
| **Gear (the game's page)** | Statut quête `R` | Status `R` | Inventario `R` | Equipo `R` | العتاد `A` | Equipamento `e` | 装备 `e` | TRAP: Italian "Inventario" is Gear, Spanish "Inventario" is Items |
| **Map** | carte `R` | Karte `R` | mappa `R` | mapa `R` | الخريطة `A` | Mapa `e` | 地图 `o` | sample: weather vane message |
| **Save file** | fichier de sauvegarde `R` | Speicherdaten `R` | file di salvataggio `R` | partida `R` | ملف الحفظ `A` | jogo salvo `e` | 存档 `e` | the game's own save, not a save state |
| **Save (the game, verb)** | sauvegarder `R` | speichern `R` | salvare `R` | guardar `R` | حفظ `A` | Salvar `EDPTZ` | 保存 `EDPTZ` |  |
| **Progress** | progression `R` | Fortschritt `e` | progressi `R` | progreso `e` | التقدم `A` | progresso `e` | 进度 `e` | "unsaved progress". The Arabic translation says تقدمك, "your progress"; the menu avoids address |
| **Heart** | cœur `R` | Herz `R` | cuore `R` | corazón `R` | قلب `A` | coração `o` | 心 `o` | the life unit |
| **Heart Container** | réceptacle de cœur `R` | Herzcontainer `R` | portacuore `R` | contenedor de corazón `R` | وعاء قلب `A` | receptáculo de coração `o` | 心之容器 `o` |  |
| **Health (HP)** | vie `o` | Herzen `o` | cuori `o` | vida `o` | القلوب `o` | vida `o` | 血量 `o` | in short labels: "low HP"; where the English says hearts, the word for Heart |
| **Pouch** | Sacoche `R` | Tasche `R` | Borsa `R` | Alforja `R` | الحقيبة `A` | Bolsa `o` | 袋子 `o` | second item slot |
| **Link** | Link `R` | Link `R` | Link `R` | Link `R` | لينك `A` | Link `e` | 林克 `o` | name of the hero |
| **Pause** | Pause `R` | PAUSE `R` | Pausa `R` | Pausa `R` | إيقاف مؤقت `A` | Pausa `e` | 暂停 `e` | the game's own Pause menu |
| **Name** | nom `R` | Name `R` | nome `R` | nombre `R` | الاسم `A` | nome `e` | 名字 `e` | name box |

## 3. The 3DS and controllers

Key names stand here and nowhere else, in the form to use everywhere (capitals too).

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Circle Pad** | pad circulaire `R` | Schiebepad `R` | pad scorrevole `R` | botón deslizante `R` | القرص الدائري `A` | Botão Deslizante `N` | 滑控钮 `N` |  |
| **C Stick** | stick C `N` | C-Stick `N` | stick C `N` | palanca C `N` | عصا C `o` | Stick C `N` | C 摇杆 `EZ` |  |
| **D-pad** | croix directionnelle `EDP` | Steuerkreuz `N` | pulsantiera `N` | cruz de control `N` | أزرار الاتجاهات `e` | direcional `e` | 十字键 `N` | Nintendo's French manual says "manette +", which now reads as "controller": do not use it. Labels and legends: fr "Croix haut", ar زر الاتجاه لأعلى (one direction: the singular) |
| **Touch Screen** | écran tactile `R` | Touchscreen `R` | touch screen `R` | pantalla táctil `R` | شاشة اللمس `A` | tela tátil `e` | 触摸屏 `N` | Portuguese for touchscreens in general: telas sensíveis ao toque |
| **Top screen** | écran supérieur `N` | oberer Bildschirm `N` | schermo superiore `EZ` | pantalla superior `N` | الشاشة العلوية `o` | tela superior `EZ` | 上屏幕 `N` |  |
| **Bottom screen** | écran inférieur `N` | unterer Bildschirm `N` | schermo inferiore `EZ` | pantalla inferior `N` | الشاشة السفلية `o` | tela inferior `EZ` | 下屏幕 `N` |  |
| **Controller** | manette `e` | Controller `EDZ` | controller `EDZ` | mando `ET` | وحدة التحكم `e` | controle `ETZ` | 手柄 `ET` | pt "controle" = controller, "controles" = controls |
| **Keyboard** | clavier `ED` | Tastatur `ED` | tastiera `ED` | teclado `ED` | لوحة المفاتيح `ED` | teclado `ED` | 键盘 `ED` |  |
| **Key (keyboard)** | touche `e` | Taste `e` | tasto `e` | tecla `e` | مفتاح `e` | tecla `e` | 键 `o` |  |
| **Button (controller)** | bouton `EDZ` | Taste `EDZ` | pulsante `EDZ` | botón `EDZ` | زر `ED` | botão `EDZ` | 按钮 `e` | German uses Taste for both; Italian separates tasto and pulsante. **Key or button** (a text that can mean either, such as "Shared key with"): fr touche ou bouton, de Taste, it tasto o pulsante, es tecla o botón, ar مفتاح أو زر, pt tecla ou botão, zh 按键. In the line "Shared key with" this is too long: fr Aussi assigné à, de Taste auch für, it Usato anche da, es Compartido con, ar مستخدم أيضا في (never مشترك, the word for the shared bindings), pt Também usado por, zh 同一按键还用于 |
| **Enter key** | Entrée `M` | EINGABE `M` | INVIO `M` | Intro `M` | Enter `M` | Enter `M` | Enter `M` | SDL prints "Return" in binding rows (input.c:79, 267) |
| **Backspace key** | Retour arrière `M` | RÜCK `M` | BACKSPACE `M` | Retroceso `M` | Backspace `M` | Backspace `M` | Backspace `M` |  |
| **Delete key** | Suppr `M` | Entf `o` | CANC `M` | Supr `M` | Delete `M` | Delete `M` | Delete `M` |  |
| **Shift key** | Maj `o` | UMSCHALT `o` | MAIUSC `o` | Mayús `o` | Shift `o` | Shift `o` | Shift `o` | The left one: fr Maj gauche, de UMSCHALT links, it MAIUSC sinistro, es Mayús izquierda, ar Shift الأيسر, pt Shift esquerdo, zh 左 Shift. SDL prints "Left Shift" in binding rows |
| **Tab key** | Tab `o` | Tab `o` | TAB `o` | Tab `o` | Tab `o` | Tab `o` | Tab `o` |  |
| **Escape key** | Échap `M` | Esc `e` | Esc `M` | Esc `M` | Esc `M` | Esc `M` | Esc `M` | the menu is "the Esc menu" everywhere |
| **Right stick** | stick droit `e` | rechter Stick `o` | levetta destra `e` | stick derecho `e` | العصا اليمنى `e` | analógico direito `e` | 右摇杆 `e` |  |
| **Deadzone** | zone morte `ED` | Totzone `e` | zona morta `ED` | zona muerta `ED` | المنطقة الميتة `ED` | zona morta `ED` | 死区 `ED` |  |
| **Binding (noun)** | assignation `e` | Belegung `e` | assegnazione `e` | asignación `e` | ربط `e` | atribuição `e` | 按键绑定 `e` | what an action is bound to: a key **or** a controller button, so never a word for only one of them. Chinese 按键 covers both. Where only the keyboard is meant: fr les touches du clavier, de Tastaturbelegung (and Tastenbelegung in the label "Reset controls to default") |
| **Unbound** | Sans assignation `o` | Nicht belegt `o` | Non assegnato `o` | Sin asignar `e` | بلا ربط `o` | Sem atribuição `o` | 未绑定 `ED` | needs no agreement with the action's name. Dolphin's pt "Sem Limites" is a wrong translation of this word. Italian "Nessuna assegnazione" is cut in the value's box |
| **Shared bindings** | assignations communes `o` | gemeinsame Belegung `o` | assegnazioni comuni `o` | asignaciones comunes `o` | الربط المشترك `o` | atribuições compartilhadas `o` | 共用绑定 `o` | the bindings that every controller without its own uses. The player can change them, so they are **not** "the defaults", and resetting them leaves own ones: never "of all controllers" |
| **Own bindings (of a controller)** | assignations propres à cette manette `o` | eigene Belegung dieses Controllers `o` | assegnazioni proprie di questo controller `o` | asignaciones propias de este mando `o` | الربط الخاص بوحدة التحكم هذه `o` | atribuições próprias deste controle `o` | 此手柄的单独绑定 `o` | what only this controller has. "Own" is the controller's, not the player's |
| **Remove own bindings** | Effacer les assignations propres `o` | Eigene Belegung entfernen `o` | Rimuovi le assegnazioni proprie `o` | Borrar las asignaciones propias `o` | مسح الربط الخاص `o` | Remover as atribuições próprias `o` | 清除单独绑定 `o` | **the controller then uses the shared bindings.** Not Reset, not "defaults", and always with the noun: a manette, a mando or a 手柄 is a device, not its bindings |
| **Custom bindings** | assignations personnalisées `o` | selbst belegte Tasten `o` | assegnazioni personalizzate `o` | tus asignaciones `o` | الربط المخصص `o` | atribuições personalizadas `o` | 自定义绑定 `o` | the ones the player set by hand, as opposed to the button layout. Not "own", which is the word for one controller's |
| **(all controllers) / (this controller)** | toutes manettes / cette manette `o` | alle Controller / dieser Controller `o` | tutti i controller / questo controller `o` | todos los mandos / este mando `o` | كل وحدات التحكم / وحدة التحكم هذه `o` | todos os controles / este controle `o` | 手柄共用 / 此手柄 `o` | after a row's label: whose binding or layout the row changes. In a French sentence: toutes les manettes. Chinese says "shared by the controllers", because one with its own bindings keeps them |
| **Target device** | Clavier ou manette `o` | Eingabegerät `o` | Dispositivo da configurare `o` | Dispositivo a configurar `o` | جهاز الإدخال `o` | Dispositivo a configurar `o` | 输入设备 `o` | whose keys or buttons the rows below show |
| **Button layout** | Disposition des boutons `o` | Tastenanordnung `o` | Disposizione pulsanti `o` | Disposición de botones `o` | توزيع الأزرار `o` | Disposição dos botões `o` | 按键布局 `e` |  |
| **Labels (a value of Button layout)** | De la manette `o` | Beschriftung `o` | Del controller `o` | Según el mando `o` | كما هو مطبوع `o` | Do controle `o` | 以手柄为准 `o` | as the letters printed on the controller say |
| **Controller light health** | Voyant de vie (manette) `o` | Controllerlicht zeigt Herzen `o` | Luce del controller in base ai cuori `o` | Luz del mando según la vida `o` | ضوء وحدة التحكم حسب القلوب `o` | Luz do controle conforme a vida `o` | 手柄灯显示血量 `o` |  |
| **Rumble / vibration** | Vibration `e` | Vibration `e` | Vibrazione `ED` | Vibración `ED` | الاهتزاز `ED` | Vibração `ED` | 震动 `ED` | never "rumore" or a sound word |
| **Hold (keep pressed)** | Maintenir enfoncé `o` | Gedrückt halten `e` | Tieni premuto `e` | Mantener pulsado `e` | الضغط باستمرار `o` | Segurar `EP` | 按住 `e` | the action works as long as the button is down. Not a long press. Beside a key in "Default: %s, hold" the short form: fr maintenir, de halten, es mantener |
| **Toggle** | Activer/désactiver `ET` | Umschalten `EDTZ` | Attiva/disattiva `EDPT` | Alternar `EDTZ` | تبديل `ET` | Alternar `EDTZ` | 切换 `EDTZ` | each press changes to the other state. "Turn hold-to-toggle on or off" is this too. After a key in "%s (toggle)": fr bascule, de Ein/Aus, it alterna, zh 切换 (the value's box is narrow; elsewhere 点按切换). Chinese 切换 is a change between things; for a plain on/off setting write 开启或关闭 |
| **Long press** | Appui long `ET` | Langes Drücken `ET` | Pressione lunga `ET` | Pulsación larga `ET` | ضغطة مطولة `o` | Pressão longa `o` | 长按 `ET` | hold for a moment to trigger something once. The menu has none today: never use these words for Hold |
| **Hold-to-toggle** | Mode bascule `e` | Umschalten statt Halten `o` | Alterna a ogni pressione `o` | Alternar al pulsar `o` | تبديل بكل ضغطة `o` | Alternar ao pressionar `o` | 点按切换 `o` | **the first press starts the action and keeps it on, the second ends it.** The help line says so in full (style guide, section 3). Not "lock", not "long press" |
| **Walk** | Marcher `o` | Gehen `e` | Camminare `o` | Caminar `o` | المشي `o` | Andar `o` | 步行 `o` |  |
| **Press a button…** | Quel bouton ? `o` | Controllertaste … `o` | Premi un pulsante… `e` | Pulsa un botón… `e` | اضغط زر وحدة التحكم… `o` | Aperte o botão… `o` | 请按手柄按钮… `o` | the menu waits for a **controller** button. The value's box is narrow; in a sentence: Appuyez sur un bouton, Drücke eine Controllertaste, Pressione um botão, 请按下手柄按钮. French and Portuguese are short here because the plain sentence is cut |
| **Press key…** | Quelle touche ? `o` | Tastaturtaste … `o` | Premi un tasto… `o` | Pulsa una tecla… `o` | اضغط على مفتاح… `o` | Aperte a tecla… `o` | 请按键盘按键… `o` | the menu waits for a **keyboard** key and refuses a controller button: say which |

## 4. Actions

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Resume game** | Reprendre la partie `o` | Weiterspielen `o` | Riprendi il gioco `o` | Reanudar la partida `o` | متابعة اللعب `o` | Continuar o jogo `e` | 继续游戏 `e` |  |
| **Cancel** | Annuler `R` | Abbrechen `R` | Annulla `R` | Cancelar `R` | إلغاء `A` | Cancelar `EDPZ` | 取消 `EDPZ` | the game's German text for the B button: "Zurück" |
| **OK** | OK `R` | OK `R` | OK `R` | Aceptar `R` | موافق `A` | OK `EDPZ` | 确定 `EDPTZ` |  |
| **Confirm** | Confirmer `R` | Bestätigen `EDT` | Conferma `R` | Confirmar `EDT` | تأكيد `A` | Confirmar `EDT` | 确认 `ET` |  |
| **Close** | Fermer `R` | Schließen `R` | Chiudi `R` | Cerrar `R` | إغلاق `A` | Fechar `EDZ` | 关闭 `EDZ` |  |
| **Back** | Retour `EPT` | Zurück `R` | Indietro `EPT` | Atrás `EP` | رجوع `EPT` | Voltar `EPT` | 返回 `EPT` |  |
| **Restart (the game)** | Redémarrer `EPTZ` | Neu starten `ET` | Riavvia `EPTZ` | Reiniciar `EPTZ` | إعادة التشغيل `EPT` | Reiniciar `EPTZ` | 重新启动 `EZ` | "Reset game" means this too; never the word for "erase". Chinese: always 重新启动, not 重启 |
| **Reset (a setting)** | Réinitialiser `ET` | Zurücksetzen `EDPTZ` | Ripristina `EZ` | Restablecer `EPZ` | استعادة (الافتراضي) `o` | Restaurar `o` | 重置 `EDPT` | TRAP: Spanish Reiniciar = restart, Restablecer = reset. Portuguese "Redefinir controles" can also mean "map them anew": write "restaurar o padrão". One controller's own bindings are **removed**, not reset: see "Remove own bindings" in section 3. Name what is reset ("the keyboard's bindings", not "the keyboard"). Arabic إعادة تعيين also means "assign again", a trap beside bindings: not used. The label "Reset controls to default" says "reset the bindings" (it Ripristina assegnazioni, ar إعادة ضبط الربط, pt Restaurar atribuições) and names no defaults: a controller's own bindings give way to the shared ones |
| **Restore defaults** | Restaurer les valeurs par défaut `EDP` | Standard wiederherstellen `ED` | Ripristina valori predefiniti `o` | Restaurar valores predeterminados `EDP` | استعادة الإعدادات الافتراضية `EP` | Restaurar padrões `EDPZ` | 恢复默认设置 `EZ` |  |
| **Quit game** | Quitter le jeu `o` | Spiel beenden `R` | Esci dal gioco `R` | Salir del juego `e` | الخروج من اللعبة `A` | Sair do jogo `e` | 退出游戏 `e` | French: the value beside it is "Quitter" |
| **Apply** | Appliquer `EDT` | Übernehmen `EDT` | Applica `EDT` | Aplicar `EDT` | تطبيق `ED` | Aplicar `EDT` | 应用 `EDT` |  |
| **Clear (a binding)** | Effacer `EDTZ` | Entfernen `e` | Rimuovi `e` | Borrar `EDPTZ` | مسح `EDPT` | Limpar `EDPTZ` | 清除 `EDPTZ` | TRAP: Italian "Cancella" = erase, not Cancel. The result ("Cleared"): fr assignation effacée, de Belegung entfernt, it assegnazione rimossa; es, pt the word for Unbound |
| **Search** | Rechercher `EDPTZ` | Suche `EDPZ` | Cerca `EDPTZ` | Buscar `EDPTZ` | بحث `EDT` | Pesquisar `EDT` | 搜索 `EDPTZ` |  |
| **Choose folder** | Choisir un dossier `e` | Ordner wählen `e` | Scegli cartella `e` | Elegir carpeta `e` | اختيار مجلد `e` | Escolher pasta `e` | 选择文件夹 `e` |  |
| **Undo** | Ne plus ignorer `o` | Rückgängig `e` | Non saltare `o` | Deshacer `e` | تراجع `e` | Desfazer `e` | 撤销 `e` | only use: a skipped version is not skipped any more. French and Italian "Annuler" / "Annulla" would read as Cancel there |
| **Open** | Ouvrir `e` | Öffnen `e` | Apri `e` | Abrir `e` | فتح `e` | Abrir `e` | 打开 `e` |  |

## 5. Values

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **On** | Oui `e` | Ein `ET` | Sì `e` | Sí `EDPT` | تشغيل `ET` | Sim `e` | 开 `ET` | no agreement: "Oui", because "Activé" would have to follow the label (vibration activée) |
| **Off** | Non `e` | Aus `EDPTZ` | No `e` | No `EDPT` | إيقاف `ED` | Não `e` | 关 `EDT` | as On |
| **Auto** | Auto `EDZ` | Automatisch `EDTZ` | Auto `EDZ` | Auto `EZ` | تلقائي `EDPT` | Auto `EZ` | 自动 `EDPTZ` |  |
| **Default** | Par défaut `EDPT` | Standard `EDTZ` | Predefinito `EPT` | Predeterminado `ET` | افتراضي `ED` | Padrão `EDPTZ` | 默认 `EDPTZ` | in "Default: %s" and as a value it stands for "the default value" (it, es: masculine, whatever the label) |
| **None (save folder)** | Aucun `EDPTZ` | Keiner `o` | Nessuna `EZ` | Ninguna `EZ` | لا توجد `o` | Nenhuma `o` | 无 `EDPTZ` | context "save folder": agrees with the row's label, see "Save folder" in section 6. Elsewhere the form that noun needs |
| **Empty (slot)** | Vide `ED` | Leer `ED` | Vuoto `ED` | Vacía `ED` | فارغة `e` | Vazio `ED` | 空 `ED` | agrees with "slot": es, ar feminine |
| **Low (vibration)** | Faible `ED` | Niedrig `EDPT` | Bassa `EDP` | Baja `EPT` | منخفض `EP` | Baixa `EPT` | 弱 `o` | context "vibration": agrees with it (fr, it, es, pt feminine) |
| **Medium (vibration)** | Moyenne `ET` | Mittel `EDPT` | Media `EP` | Media `ET` | متوسط `EDP` | Média `ET` | 中 `o` |  |
| **High (vibration)** | Forte `e` | Hoch `EDPT` | Alta `EDPT` | Alta `ET` | مرتفع `o` | Alta `EPT` | 强 `o` |  |
| **Unavailable** | Indisponible `e` | Nicht verfügbar `e` | Non disponibile `e` | No disponible `e` | غير متاح `e` | Indisponível `e` | 不可用 `e` | Beside "slot": ar غير متاحة |
| **Forced off from outside ("Env Off")** | Non (imposé) `o` | Aus (extern) `o` | No (forzato) `o` | No (forzado) `o` | معطل بمتغير بيئة `o` | Não (forçado) `o` | 关（环境变量） `o` | an environment variable switched it off; pt not "imposto", which reads as "tax" |
| **System default (audio device)** | Du système `o` | Systemstandard `o` | Di sistema `o` | El del sistema `o` | افتراضي النظام `o` | Do sistema `o` | 系统默认 `o` | a help line quotes the value in exactly these words |
| **Unlimited** | Illimitée `ED` | Unbegrenzt `EDP` | Illimitata `e` | Ilimitada `e` | غير محدودة `e` | Ilimitada `e` | 无限制 `EDP` | only for the game speed: agrees with "speed" |
| **Smooth (filter)** | Lisse `e` | Weich `o` | Morbido `e` | Suave `e` | ناعمة `e` | Suave `e` | 平滑 `e` | agrees with "Texture filter", the only row that has it (ar, pt feminine) |
| **Crisp (filter)** | Net `e` | Scharf `o` | Nitido `e` | Nítido `e` | حادة `e` | Nítida `e` | 锐利 `e` | as Smooth |

## 6. Save states

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Save state (noun)** | état `e` | Savestate `e` | stato `e` | estado `e` | الحالة `e` | estado `e` | 即时存档 `e` | a snapshot, not the game's save. Standing alone, as a toast's name: fr État du jeu, ar حالة اللعبة, pt Estado do jogo |
| **Save state (action)** | Sauvegarder l'état `ED` | Savestate speichern `ET` | Salva stato `EPTZ` | Guardar estado `EDPZ` | حفظ الحالة `EDPT` | Salvar estado `EDZ` | 保存即时存档 `e` |  |
| **Load state (action)** | Charger l'état `e` | Savestate laden `ET` | Carica stato `EPTZ` | Cargar estado `EDPZ` | تحميل الحالة `EDPT` | Carregar estado `EDZ` | 读取即时存档 `e` |  |
| **Slot** | Emplacement `e` | Slot `e` | Slot `e` | Ranura `e` | خانة `e` | Slot `e` | 存档位 `o` | Chinese: not 插槽, which is a socket for hardware. RetroArch's ar "خانة الولاية" says "slot of the province". In the narrow value of the row "Save state slot": fr "N° 3 : …", es "N.º 3: …", ar and zh only the number ("3: …"), and "3: …" in every language where the rest is long (path too long, not available). The badge of a filled slot: fr "ÉTAT 3 · …", because EMPLACEMENT leaves no room for the date |
| **Save folder (the row)** | Lot de sauvegardes `o` | Speicherdaten-Ordner `o` | Cartella salvataggi `o` | Carpeta de partidas `o` | مجموعة ملفات الحفظ `o` | Pasta de jogos salvos `o` | 存档集 `o` | which save set. The row below **replaces the game's saves** by it and must say so: remplacer, ersetzen, sostituire, reemplazar, استبدال, substituir (pt "trocar" reads as switching), 替换; never "choose another folder" |
| **Save set** | Lot de sauvegardes `o` | Speicherdaten-Paket `o` | Set di salvataggi `o` | Conjunto de partidas guardadas `o` | مجموعة ملفات حفظ `o` | Conjunto de jogos salvos `o` | 存档集 `o` | a folder of practice saves. French not "Jeu de …": "Jeu" is the File section; German not "Speicherstand" |
| **Backup** | copie de secours `o` | Sicherung `e` | copia di backup `o` | copia de seguridad `e` | نسخة احتياطية `e` | backup `e` | 备份 `e` | must not sound like the game's own save (fr sauvegarde) |
| **Replace a save state** | remplacer `o` | überschreiben `o` | sovrascrivere `o` | sobrescribir `o` | استبدال `o` | substituir `o` | 覆盖 `o` | the state in that slot is lost. The game's own saves are replaced by a save set's: see "Save folder" |
| **This run only** | cette session seulement `o` | nur bis zum Beenden `o` | solo per questa sessione `o` | solo en esta sesión `o` | لهذه الجلسة فقط `o` | só nesta sessão `o` | 仅本次运行 `o` | until the game is closed. It stands first in the line, because the end can be cut |

## 7. Picture

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Fullscreen** | Plein écran `EPZ` | Vollbild `EPZ` | Schermo intero `EPZ` | Pantalla completa `EPZ` | ملء الشاشة `e` | Tela cheia `EP` | 全屏 `EZ` |  |
| **Widescreen** | Format large `o` | Breitbild `e` | Formato panoramico `o` | Formato panorámico `o` | شاشة عريضة `e` | Tela panorâmica `o` | 宽屏 `e` |  |
| **Resolution (internal)** | Résolution interne `ED` | Interne Auflösung `EDPZ` | Risoluzione interna `EDPZ` | Resolución interna `EDPZ` | الدقة الداخلية `EDP` | Resolução interna `EDPZ` | 内部分辨率 `EDPZ` | RAM and "scale" words mislead: call it resolution |
| **VSync** | VSync | VSync | VSync | VSync | VSync | VSync | VSync | the row's label is not translated (SPEC 6.5), so every text that names the setting says VSync. Only that row's own help may explain it (ar المزامنة العمودية, zh 垂直同步) |
| **Frame rate** | Fréquence d'images `e` | Bildrate `e` | Frequenza fotogrammi `e` | Frecuencia de fotogramas `e` | معدل الإطارات `e` | Taxa de quadros `e` | 帧率 `e` | the value beside it is "60 Hz" or "120 Hz", so not "images per second" |
| **Refresh rate** | Fréquence de rafraîchissement `e` | Bildwiederholrate `EP` | Frequenza di aggiornamento `e` | Frecuencia de actualización `EP` | معدل التحديث `EP` | Taxa de atualização `EP` | 刷新率 `EP` |  |
| **Texture filter** | Filtrage des textures `EP` | Texturfilter `EP` | Filtro texture `EP` | Filtrado de texturas `EDP` | تصفية النسيج `ED` | Filtragem de texturas `o` | 纹理过滤 `ED` |  |
| **Integer scale** | Échelle entière `o` | Ganzzahlige Skalierung `ET` | Scala intera `ET` | Escala entera `o` | تكبير بعدد صحيح `o` | Escala inteira `e` | 整数缩放 `ET` |  |
| **Brightness** | Luminosité `EP` | Helligkeit `EP` | Luminosità `EP` | Brillo `EP` | السطوع `o` | Brilho `EP` | 亮度 `EP` |  |
| **Contrast** | Contraste `EPT` | Kontrast `EPT` | Contrasto `EPT` | Contraste `EPT` | التباين `EPT` | Contraste `EPT` | 对比度 `EPT` |  |
| **Camera zoom out** (the English label) | Distance de la caméra `e` | Kameraabstand `e` | Distanza telecamera `e` | Distancia de la cámara `e` | مسافة الكاميرا `e` | Distância da câmera `e` | 镜头距离 `o` | translate as "camera distance": "zoom" suggests nearer. In a sentence Italian adds the article: distanza della telecamera |
| **Colour vision** | Daltonisme `o` | Farbfehlsichtigkeit `o` | Daltonismo `o` | Daltonismo `o` | وضع عمى الألوان `o` | Daltonismo `o` | 色觉辅助 `o` | values: Protanopia, Deuteranopia, Tritanopia |
| **Menu UI scale** | Taille du menu `o` | Menügröße `o` | Dimensioni del menu `o` | Tamaño del menú `o` | حجم القائمة `e` | Tamanho do menu `o` | 菜单大小 `o` | means: the size of this menu |
| **Workspace / Compact (values of Pause menu layout)** | Étendue / Compacte `o` | Vollansicht / Kompakt `o` | Estesa / Compatta `o` | Amplia / Compacta `o` | موسع / مدمج `o` | Ampla / Compacta `o` | 展开 / 紧凑 `o` | the menu's sections at the side, or in a bar on top. Not the word "workspace" (zh 工作区), which says nothing here |

## 8. Screens and windows

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Single-screen mode** | Un seul écran `EZ` | Einzelbildschirm `EZ` | Schermo singolo `EZ` | Pantalla única `EZ` | شاشة واحدة `o` | Tela única `EZ` | 单屏 `EZ` |  |
| **Two windows** | Deux fenêtres `o` | Zwei Fenster `o` | Due finestre `o` | Dos ventanas `o` | نافذتان `o` | Duas janelas `o` | 双窗口 `o` | values of "Window mode (F5)". The label is "Windows", not "windowed", which would be the opposite of fullscreen (de Fenster, not Fenstermodus; zh 窗口, not 窗口模式) |
| **Joined** | Une fenêtre `o` | Ein Fenster `o` | Finestra unica `o` | Una ventana `o` | نافذة واحدة `o` | Uma janela `o` | 单窗口 `o` | both 3DS screens in one window. A state beside "Two windows", not an action (zh 合并窗口 only for "merge the windows") |
| **Screen layout** | Disposition des écrans `EZ` | Bildschirmanordnung `EZ` | Disposizione schermi `e` | Disposición de pantallas `o` | ترتيب الشاشات `o` | Disposição das telas `o` | 屏幕布局 `EZ` | Its values: "Default (top above bottom)" fr Verticale, de Untereinander, it Verticale, es, pt Vertical, ar عمودي, zh 上下排列. "Large top + small bottom" fr Haut agrandi, de Oben groß, it Superiore grande, es Superior grande, ar العلوية أكبر, pt Superior maior, zh 上屏幕放大. "Picture in picture" fr Incrustation, de Bild im Bild, it Picture in picture, es Imagen en imagen, ar صورة داخل صورة, pt Sobrepostas, zh 画中画 |
| **Swap screens** | Permuter les écrans `EZ` | Bildschirme tauschen `EZ` | Inverti schermi `EZ` | Intercambiar pantallas `EZ` | تبديل الشاشتين `o` | Trocar telas `EZ` | 交换屏幕 `EZ` |  |
| **Front screen** | Écran de devant `o` | Vorderer Bildschirm `o` | Schermo davanti `o` | Pantalla delantera `o` | الشاشة في المقدمة `o` | Tela da frente `o` | 显示在前的屏幕 `o` | which of the two lies on top where they overlap. Chinese not 置顶 or 前方, which are heard as positions |
| **Side by side** | Côte à côte `EZ` | Nebeneinander `EZ` | Affiancati `o` | Lado a lado `e` | جنبا إلى جنب `e` | Lado a lado `EZ` | 并排 `e` |  |
| **On-screen controls** | Commandes tactiles `EP` | Bildschirmtasten `e` | Comandi su schermo `o` | Controles en pantalla `e` | أزرار على الشاشة `o` | Controles na tela `e` | 屏幕按键 `e` |  |
| **Second display** | Écran secondaire `o` | Zweites Display `o` | Secondo display `o` | Pantalla secundaria `o` | شاشة إضافية `o` | Tela secundária `o` | 副屏 `o` | only on Android: a handheld's built-in second screen (Auto takes only that one) or a connected display (On). So neither "monitor" nor "external". **Monitor** is right only in rows a PC alone has (Fullscreen, Frame rate); in a text that also shows on a phone (VSync) write écran, Display, schermo, pantalla, tela, 屏幕 |

## 9. Sound, background, updates, support

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Volume** | Volume `EDZ` | Lautstärke `EDTZ` | Volume `EDZ` | Volumen `EDTZ` | مستوى الصوت `ET` | Volume `EDZ` | 音量 `EDTZ` |  |
| **Audio device** | Sortie audio `o` | Audiogerät `e` | Dispositivo audio `e` | Dispositivo de audio `e` | جهاز الصوت `e` | Dispositivo de áudio `e` | 音频设备 `e` | French "périphérique de sortie" does not say that it is sound |
| **In the background** | en arrière-plan `e` | im Hintergrund `e` | in background `e` | en segundo plano `e` | في الخلفية `e` | em segundo plano `e` | 后台 `e` | while another program has the focus |
| **Mute** | Couper le son `e` | Stummschalten `ET` | Silenzia `e` | Silenciar `EDPT` | كتم الصوت `e` | Silenciar `e` | 静音 `EDPT` |  |
| **Update (noun)** | mise à jour `EZ` | Update `EDZ` | aggiornamento `EZ` | actualización `EZ` | تحديث `e` | atualização `EZ` | 更新 `ED` |  |
| **Auto check for updates (setting)** | Recherche auto de mises à jour `o` | Automatische Update-Suche `o` | Controllo automatico aggiornamenti `o` | Búsqueda automática de actualizaciones `o` | البحث التلقائي عن تحديثات `o` | Verificar atualizações ao iniciar `o` | 自动检查更新 `o` | a switch, not an action: a bare verb reads as "check now". Portuguese says when ("ao iniciar"), which makes the verb a setting; its noun and the full French one are too wide for the row |
| **Check for updates** | Rechercher des mises à jour `ED` | Nach Updates suchen `o` | Controlla aggiornamenti `o` | Buscar actualizaciones `EDZ` | البحث عن تحديثات `o` | Verificar atualizações `ED` | 检查更新 `EDZ` |  |
| **Update status (the row)** | Statut des mises à jour `o` | Update-Status `o` | Stato aggiornamenti `o` | Actualizaciones `o` | حالة التحديث `o` | Status da atualização `o` | 更新状态 `o` | its values: "Up to date (v0.8.0)" fr À jour, de Aktuell, it Aggiornato, es Al día, ar لا جديد, pt Em dia, zh 已是最新; "Not checked (off)" fr Pas de recherche, de Suche ist aus, it Controllo disattivato, es No se buscan, ar البحث متوقف, pt Sem verificação, zh 未检查（已关闭） |
| **Install** | Installer `EDP` | Installieren `EDP` | Installa `EDP` | Instalar `EDP` | تثبيت `EDP` | Instalar `EDP` | 安装 `EDP` |  |
| **Remind me later** | Me rappeler plus tard `ED` | Später erinnern `o` | Ricordamelo più tardi `o` | Recordar más tarde `ED` | ذكرني لاحقا `ED` | Lembrar mais tarde `e` | 稍后提醒 `o` |  |
| **Skip this version** | Ignorer cette version `o` | Diese Version überspringen `o` | Salta questa versione `o` | Omitir esta versión `o` | تخطي هذا الإصدار `o` | Pular esta versão `o` | 跳过此版本 `o` |  |
| **Bug report** | rapport de bug `o` | Fehlerbericht `e` | segnalazione di bug `e` | informe de errores `o` | تقرير الأخطاء `o` | relatório de erros `o` | 错误报告 `e` | the report itself stays in English (D5) |
| **Log file** | journal `EDT` | Protokolldatei `e` | file di log `e` | archivo de registro `e` | ملف السجل `o` | arquivo de log `o` | 日志文件 `e` |  |
| **Terminal / console** | terminal, console `o` | Terminal, Konsole `o` | terminale, console `o` | terminal, consola `o` | الطرفية `o` | terminal, console `o` | 终端 `o` | where the game was started from. Chinese not 控制台, which is also a games console |
| **Built (a date)** | Compilé le `o` | Erstellt am `o` | Compilato il `o` | Compilado el `o` | تاريخ البناء `o` | Compilado em `o` | 编译日期 `o` | the day this copy was compiled, not the day of the release. Built from source: ar مبنية من الكود المصدري, zh 从源代码编译 (never 构建) |

## 10. Advanced

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Show FPS** | Afficher les FPS `o` | FPS anzeigen `ED` | Mostra FPS `ED` | Mostrar FPS `ED` | عرض FPS `o` | Mostrar FPS `ED` | 显示 FPS `ED` |  |
| **Prewarm shaders** | Préparer les shaders `o` | Shader vorbereiten `o` | Prepara gli shader `o` | Preparar shaders `o` | تجهيز المظللات `o` | Preparar os shaders `o` | 预编译着色器 `o` | say what it does: prepare / compile |
| **Emulation speed** | Vitesse du jeu `e` | Spielgeschwindigkeit `o` | Velocità di gioco `o` | Velocidad del juego `o` | سرعة اللعبة `o` | Velocidade do jogo `e` | 游戏速度 `e` | means: the speed of the game. The port is not an emulator, so never "emulation" |
| **Particles** | Particules `e` | Partikel `o` | Particelle `e` | Partículas `e` | الجسيمات `o` | Partículas `e` | 粒子效果 `o` | Their result notes in German and Arabic say hidden / shown (ausgeblendet, تم إخفاء): Arabic تم إيقاف reads as "stopped moving" |
| **Distance fog** | Brouillard `e` | Nebel `e` | Nebbia `e` | Niebla `e` | الضباب `e` | Névoa `e` | 远景雾效 `o` |  |
| **Warp** | se téléporter; zone / salle d'arrivée `o` | warpen; Warp-Gebiet `o` | teletrasportare `o` | ir al destino `o` | الانتقال `o` | teleportar `o` | 传送 `o` | developer tools |
| **Spawn** | créer `o` | erzeugen `o` | generare `o` | crear `o` | إضافة `o` | criar `o` | 生成 `o` | developer tools. Arabic not إظهار, which would show an enemy that is there already |

**Another build:** "(other build)" beside a save state means only that another version of this program made it, older or newer:
fr autre version, de andere Version, it altra versione, es otra versión, ar إصدار مختلف, pt outra versão, zh 其他版本. Never "older".

**The game's language, not the menu's:** "Arabic names show only in Arabic" depends on the game language. Write it out: "with the
game in Arabic".

## False friends found while checking

| Do not | Because |
|---|---|
| Italian "Inventario" for Items | it is the game's **Gear** page; Items is "Strumenti". In Spanish "Inventario" **is** Items and Gear is "Equipo" |
| French "manette +" for the D-pad (Nintendo's 3DS manual) | "manette" is the whole controller to a PC player |
| German "Spielstand" for save state | it is also the game's own save; Dolphin, PPSSPP and Azahar use it, RetroArch says "Savestate" and stays clear |
| Chinese 插槽 for a save slot | a socket for hardware; a place for a save is 存档位 |
| Arabic الضغط المطول or Chinese 长按 for Hold | they mean a long press; Hold is الضغط باستمرار and 按住 |
| French "touche assignée", Arabic ربط الأزرار for a binding | the first is only a key, the second only a button |
| Chinese 存档 alone for save state | it is the game's own save; 即时存档 is the snapshot |
| Spanish "Reiniciar" for Reset (a setting) | it means restart the game |
| German "Zurücksetzen" for "Reset game" | it can be read as wiping progress; the row restarts the game |
| Italian "Cancella" for Cancel | it means erase |
| Portuguese "Redefinir" for the reset of the controls | "map them anew": a player would wipe the bindings by mistake |
| Chinese 窗口模式, Spanish "Modo de ventana" for Window mode | windowed as opposed to fullscreen; the row chooses one window or two |
| Spanish "de forma segura", German "sicher" for "close safely" | sounds as if progress were saved; it is not: write "correctly" |
| Arabic إعادة تعيين for Reset, beside bindings | also "assign again": write استعادة الافتراضي, or إعادة ضبط where the result need not be the defaults |
| "Monitor" or "external" for Second display | the row is for a handheld's built-in second screen too |
| Portuguese "controle" and "controles" | first is the gamepad, second the controls: never abbreviate |
| Arabic خانة الولاية (RetroArch, State Slot) | "slot of the province": a machine-translation error of "state" |
| Portuguese "Sem Limites" (Dolphin, Unbound) | "without limits": same kind of error |
| Any "emulation speed", though the English label says so | the port is not an emulator; call it the game's speed |

## Terms that a native speaker should judge first

Use the word in the tables until then.

1. Arabic slot: خانة (used here) or فتحة (more common in the emulators: Dolphin, PPSSPP, some RetroArch).
2. Arabic controller: وحدة التحكم (used here) or ذراع التحكم (Dolphin uses both).
3. Portuguese Circle Pad: "Botão Deslizante" is from the European manual and long for a label; Azahar's Brazilian text keeps "Circle Pad".
4. Portuguese touch screen: "tela tátil"; no Nintendo-hosted Brazilian manual was found.
5. Chinese Circle Pad: 滑控钮 is iQue's official word; players and emulators often say 摇杆 (Azahar: 方向摇杆).
6. Portuguese and Chinese names for Items, Gear, Pouch: the two fan translations were not at hand. Compare with their
   screenshots or ask their makers, so that the menu and the game say the same.
7. German Backspace: "RÜCK" (used here, short enough for the footer) or "Rücktaste", as people say.
8. Hold-to-toggle in every language, and Unbound in Arabic: our own wording, no emulator has the same setting.
9. French save state: "état" (used here; Dolphin, PPSSPP) or "sauvegarde instantanée" (RetroArch: clearer, but twice as long).
10. French "Quel bouton ?" and "Quelle touche ?" while the menu waits: does it read as "press one now"?
11. Arabic: الربط المشترك / الربط الخاص, لا جديد for "up to date", معطل بمتغير بيئة. Chinese: 以手柄为准, 手柄共用, 展开. German:
    "Umschalten statt Halten", "Speicherdaten-Paket". Italian: "assegnazioni proprie". Portuguese: "Em dia".

## Sources

- The game's text in its five European languages, and the Arabic translation this repo ships. No game text is kept here, only
  single terms.
- Nintendo of Europe, New Nintendo 3DS / XL manuals: `https://www.nintendo.com/eu/media/downloads/support_1/new_nintendo_3ds/` files
  `NewNintendo3DS_NewNintendo3DSXL_OperationsManual_EUA.pdf` (de, fr), `..._EUB.pdf` (es, it, pt), `NewNintendo2DSXL_OperationsManual_POR.pdf` (pt).
- iQue 3DS XL manual (Simplified Chinese): `https://www.ique.com/3ds/support/iQue3dsxlmanual.pdf`.
- Microsoft Localization Style Guides: index `https://learn.microsoft.com/en-us/globalization/reference/microsoft-style-guides`.
- Dolphin `Languages/po`, PPSSPP `assets/lang`, Azahar `dist/languages` (no Arabic), all at master on 2026-12-22; RetroArch `intl/msg_hash_*.h` at v1.19.1.
  These are GPL works: they were used to check single words, not to copy sentences.
