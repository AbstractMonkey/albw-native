# Menu glossary: English to seven languages (119 terms)

For everyone who translates the port's menu, person or model. Read it with [STYLE-GUIDE.md](STYLE-GUIDE.md); the design is
[SPEC-menu-language.md](../../docs/specs/SPEC-menu-language.md).

One term, one translation, everywhere in the menu. The mark after each word says how it was checked; a script looked every
marked word up in its source on 2026-12-22. **Nobody who speaks the languages natively has read this table yet.** If a word
is wrong, change it here and in the `.po` file, and say why.

| Mark | Meaning | Trust |
|---|---|---|
| `R` | in the game's own text in that language (only single terms are quoted) | verified |
| `A` | in the Arabic translation this repo already ships (`native/arabic/recipes.bin`), compared without vowel marks | verified: a fan translation, but the one the player sees |
| `N` | in a Nintendo / iQue hardware manual. Portuguese is the **European** manual | verified (pt: check for Brazil) |
| `M` | in Microsoft's style guide for that language (key names) | verified |
| `E…` | an emulator translates the same English term this way: D Dolphin, P PPSSPP, Z Azahar, T RetroArch v1.19.1 | verified as in use, by volunteers |
| `e` | the words occur in an emulator's translation, but not as the answer to this term | weak |
| `o` | own knowledge | unverified: ask a reviewer about these first |

Lower or upper case is as a label would start; inside a sentence follow the style guide. Colour words, `%s` and
values agree with the noun they stand beside (see the notes).

## 1. The menu's own sections (context matters more than the English word)

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **File (section)** | Jeu `e` | Spiel `e` | Gioco `e` | Juego `e` | اللعبة `e` | Jogo `e` | 游戏 `e` | holds Resume, save states, save sets, language, reset, quit: translate as "Game", not as a computer file |
| **Display (section)** | Graphismes `EDPZ` | Grafik `EDPZ` | Grafica `EPZ` | Gráficos `EDPZ` | الرسومات `ED` | Gráficos `EDPZ` | 画面 `e` | picture settings; must differ from "Screens" |
| **Screens (section)** | Écrans `e` | Bildschirme `e` | Schermi `e` | Pantallas `e` | الشاشات `e` | Telas `e` | 屏幕 `e` | the two 3DS screens and their windows |
| **Controls (section)** | Commandes `EP` | Steuerung `ETZ` | Comandi `EZ` | Controles `EPTZ` | التحكم `EPT` | Controles `EPTZ` | 控制 `ETZ` | also holds volume |
| **Support (section)** | Assistance `e` | Support `o` | Supporto `ED` | Ayuda `ED` | الدعم `ED` | Suporte `ED` | 支持 `ED` | updates, logs, bug report, about |
| **Advanced (section)** | Avancé `EDZ` | Erweitert `ED` | Avanzate `EDZ` | Avanzado `ED` | خيارات متقدمة `ED` | Avançado `EDZ` | 高级 `ED` |  |
| **Settings** | Paramètres `EP` | Einstellungen `EDPT` | Impostazioni `EDPT` | Ajustes `EDPT` | الإعدادات `EPT` | Configurações `EDPT` | 设置 `EDPT` |  |
| **Menu language** | Langue du menu `o` | Menüsprache `o` | Lingua del menu `o` | Idioma del menú `o` | لغة القائمة `o` | Idioma do menu `o` | 菜单语言 `o` | new setting (D1) |
| **Game language** | Langue du jeu `e` | Spielsprache `e` | Lingua del gioco `e` | Idioma del juego `e` | لغة اللعبة `e` | Idioma do jogo `e` | 游戏语言 `e` | existing row |
| **Language** | Langue `EDPTZ` | Sprache `EDPTZ` | Lingua `EDPTZ` | Idioma `EDPTZ` | اللغة `EDPT` | Idioma `EDPTZ` | 语言 `EDPTZ` |  |

## 2. Things in the game

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Items (the game's page)** | Inventaire `R` | Items `R` | Strumenti `R` | Inventario `R` | الأدوات `A` | Itens `e` | 道具 `e` | button on the 3DS bottom screen |
| **Gear (the game's page)** | Statut quête `R` | Status `R` | Inventario `R` | Equipo `R` | العتاد `A` | Equipamento `e` | 装备 `e` | TRAP: Italian "Inventario" is Gear, Spanish "Inventario" is Items |
| **Map** | carte `R` | Karte `R` | mappa `R` | mapa `R` | الخريطة `A` | Mapa `e` | 地图 `o` | sample: weather vane message |
| **Save file** | fichier de sauvegarde `R` | Speicherdaten `R` | file di salvataggio `R` | partida `R` | ملف الحفظ `A` | jogo salvo `e` | 存档 `e` | the game's own save, not a save state |
| **Save (the game, verb)** | sauvegarder `R` | speichern `R` | salvare `R` | guardar `R` | حفظ `A` | Salvar `EDPTZ` | 保存 `EDPTZ` |  |
| **Progress** | progression `R` | Fortschritt `e` | progressi `R` | progreso `e` | تقدمك `A` | progresso `e` | 进度 `e` | "unsaved progress" |
| **Heart** | cœur `R` | Herz `R` | cuore `R` | corazón `R` | قلب `A` | coração `o` | 心 `o` | the life unit |
| **Heart Container** | réceptacle de cœur `R` | Herzcontainer `R` | portacuore `R` | contenedor de corazón `R` | وعاء قلب `A` | receptáculo de coração `o` | 心之容器 `o` |  |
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
| **D-pad** | croix directionnelle `EDP` | Steuerkreuz `N` | pulsantiera `N` | cruz de control `N` | أزرار الاتجاهات `e` | direcional `e` | 十字键 `N` | Nintendo's French manual says "manette +", which now reads as "controller": do not use it |
| **Touch Screen** | écran tactile `R` | Touchscreen `R` | touch screen `R` | pantalla táctil `R` | شاشة اللمس `A` | tela tátil `e` | 触摸屏 `N` |  |
| **Top screen** | écran supérieur `N` | oberer Bildschirm `N` | schermo superiore `EZ` | pantalla superior `N` | الشاشة العلوية `o` | tela superior `EZ` | 上屏幕 `N` |  |
| **Bottom screen** | écran inférieur `N` | unterer Bildschirm `N` | schermo inferiore `EZ` | pantalla inferior `N` | الشاشة السفلية `o` | tela inferior `EZ` | 下屏幕 `N` |  |
| **Controller** | manette `e` | Controller `EDZ` | controller `EDZ` | mando `ET` | وحدة التحكم `e` | controle `ETZ` | 手柄 `ET` | pt "controle" = controller, "controles" = controls |
| **Keyboard** | clavier `ED` | Tastatur `ED` | tastiera `ED` | teclado `ED` | لوحة المفاتيح `ED` | teclado `ED` | 键盘 `ED` |  |
| **Key (keyboard)** | touche `e` | Taste `e` | tasto `e` | tecla `e` | مفتاح `e` | tecla `e` | 按键 `e` |  |
| **Button (controller)** | bouton `EDZ` | Taste `EDZ` | pulsante `EDZ` | botón `EDZ` | زر `ED` | botão `EDZ` | 按钮 `e` | German uses Taste for both; Italian separates tasto and pulsante |
| **Enter key** | Entrée `M` | EINGABE `M` | INVIO `M` | Intro `M` | Enter `M` | Enter `M` | Enter `M` | SDL prints "Return" in binding rows (input.c:79, 267) |
| **Backspace key** | Retour arrière `M` | RÜCK `M` | BACKSPACE `M` | Retroceso `M` | Backspace `M` | Backspace `M` | Backspace `M` |  |
| **Delete key** | Suppr `M` | Entf `o` | CANC `M` | Supr `M` | Delete `M` | Delete `M` | Delete `M` |  |
| **Shift key** | Maj `o` | UMSCHALT `o` | MAIUSC `o` | Mayús `o` | Shift `o` | Shift `o` | Shift `o` |  |
| **Tab key** | Tab `o` | Tab `o` | TAB `o` | Tab `o` | Tab `o` | Tab `o` | Tab `o` |  |
| **Escape key** | Échap `M` | Esc `e` | Esc `M` | Esc `M` | Esc `M` | Esc `M` | Esc `M` | the menu is "the Esc menu" everywhere |
| **Right stick** | stick droit `e` | rechter Stick `o` | levetta destra `e` | stick derecho `e` | العصا اليمنى `e` | analógico direito `e` | 右摇杆 `e` |  |
| **Deadzone** | zone morte `ED` | Totzone `e` | zona morta `ED` | zona muerta `ED` | المنطقة الميتة `ED` | zona morta `ED` | 死区 `ED` |  |
| **Binding (noun)** | touche assignée `o` | Belegung `e` | assegnazione `e` | asignación `e` | ربط الأزرار `o` | atribuição `e` | 按键绑定 `e` |  |
| **Unbound** | Non assigné `o` | Nicht belegt `o` | Non assegnato `ED` | Sin asignar `e` | غير محدد `ED` | Não atribuído `o` | 未绑定 `ED` | Dolphin's pt "Sem Limites" is a wrong translation of this word |
| **Button layout** | Disposition des boutons `o` | Tastenanordnung `o` | Disposizione dei pulsanti `o` | Disposición de los botones `o` | توزيع الأزرار `o` | Disposição dos botões `o` | 按键布局 `e` |  |
| **Rumble / vibration** | Vibration `e` | Vibration `e` | Vibrazione `ED` | Vibración `ED` | الاهتزاز `ED` | Vibração `ED` | 震动 `ED` | never "rumore" or a sound word |
| **Hold (keep pressed)** | Maintenir `ET` | Halten `EPT` | Tieni premuto `e` | Mantener pulsado `e` | الضغط المطول `o` | Segurar `EP` | 按住 `e` |  |
| **Hold-to-toggle** | Maintien verrouillé `o` | Umschalten statt Halten `o` | Pressione alternata `o` | Alternar al pulsar `o` | تثبيت الضغط `o` | Alternar ao pressionar `o` | 按一下保持 `o` | press once = held, press again = let go |
| **Walk** | Marcher `o` | Gehen `e` | Camminare `o` | Caminar `o` | المشي `o` | Andar `o` | 步行 `o` |  |
| **Press a button…** | Appuyez sur un bouton… `e` | Taste drücken … `e` | Premi un pulsante… `e` | Pulsa un botón… `e` | اضغط زرا... `o` | Pressione um botão… `e` | 请按按钮… `o` |  |

## 4. Actions

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Resume game** | Reprendre la partie `o` | Weiterspielen `o` | Riprendi il gioco `o` | Reanudar la partida `o` | متابعة اللعب `o` | Continuar o jogo `e` | 继续游戏 `e` |  |
| **Cancel** | Annuler `R` | Abbrechen `R` | Annulla `R` | Cancelar `R` | إلغاء `A` | Cancelar `EDPZ` | 取消 `EDPZ` | the game's German text for the B button: "Zurück" |
| **OK** | OK `R` | OK `R` | OK `R` | Aceptar `R` | موافق `A` | OK `EDPZ` | 确定 `EDPTZ` |  |
| **Confirm** | Confirmer `R` | Bestätigen `EDT` | Conferma `R` | Confirmar `EDT` | تأكيد `A` | Confirmar `EDT` | 确认 `ET` |  |
| **Close** | Fermer `R` | Schließen `R` | Chiudi `R` | Cerrar `R` | إغلاق `A` | Fechar `EDZ` | 关闭 `EDZ` |  |
| **Back** | Retour `EPT` | Zurück `R` | Indietro `EPT` | Atrás `EP` | رجوع `EPT` | Voltar `EPT` | 返回 `EPT` |  |
| **Restart (the game)** | Redémarrer `EPTZ` | Neu starten `ET` | Riavvia `EPTZ` | Reiniciar `EPTZ` | إعادة التشغيل `EPT` | Reiniciar `EPTZ` | 重新启动 `EZ` | "Reset game" means this too; never the word for "erase" |
| **Reset (a setting)** | Réinitialiser `ET` | Zurücksetzen `EDPTZ` | Ripristina `EZ` | Restablecer `EPZ` | إعادة تعيين `EDT` | Redefinir `ED` | 重置 `EDPT` | TRAP: Spanish Reiniciar = restart, Restablecer = reset |
| **Restore defaults** | Restaurer les valeurs par défaut `EDP` | Standard wiederherstellen `ED` | Ripristina predefiniti `EDP` | Restaurar valores predeterminados `EDP` | استعادة الإعدادات الافتراضية `EP` | Restaurar padrões `EDPZ` | 恢复默认设置 `EZ` |  |
| **Quit game** | Quitter `R` | Spiel beenden `R` | Esci dal gioco `R` | Salir del juego `e` | الخروج من اللعبة `A` | Sair do jogo `e` | 退出游戏 `e` |  |
| **Apply** | Appliquer `EDT` | Übernehmen `EDT` | Applica `EDT` | Aplicar `EDT` | تطبيق `ED` | Aplicar `EDT` | 应用 `EDT` |  |
| **Clear (a binding)** | Effacer `EDTZ` | Entfernen `e` | Rimuovi `e` | Borrar `EDPTZ` | مسح `EDPT` | Limpar `EDPTZ` | 清除 `EDPTZ` | TRAP: Italian "Cancella" = erase, not Cancel |
| **Search** | Rechercher `EDPTZ` | Suche `EDPZ` | Cerca `EDPTZ` | Buscar `EDPTZ` | بحث `EDT` | Pesquisar `EDT` | 搜索 `EDPTZ` |  |
| **Choose folder** | Choisir un dossier `e` | Ordner wählen `e` | Scegli cartella `e` | Elegir carpeta `e` | اختيار مجلد `e` | Escolher pasta `e` | 选择文件夹 `e` |  |
| **Undo** | Annuler `e` | Rückgängig `e` | Annulla `e` | Deshacer `e` | تراجع `e` | Desfazer `e` | 撤销 `e` | French and Italian use the word for Cancel: name the object |
| **Open** | Ouvrir `e` | Öffnen `e` | Apri `e` | Abrir `e` | فتح `e` | Abrir `e` | 打开 `e` |  |

## 5. Values

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **On** | Activé `EDPT` | Ein `ET` | Attivato `ET` | Sí `EDPT` | تشغيل `ET` | Ligado `ET` | 开 `ET` |  |
| **Off** | Désactivé `EPTZ` | Aus `EDPTZ` | Disattivato `ET` | No `EDPT` | إيقاف `ED` | Desligado `EDPT` | 关 `EDT` |  |
| **Auto** | Auto `EDZ` | Automatisch `EDTZ` | Auto `EDZ` | Auto `EZ` | تلقائي `EDPT` | Auto `EZ` | 自动 `EDPTZ` |  |
| **Default** | Par défaut `EDPT` | Standard `EDTZ` | Predefinito `EPT` | Predeterminado `ET` | افتراضي `ED` | Padrão `EDPTZ` | 默认 `EDPTZ` |  |
| **None** | Aucun `EDPTZ` | Keine `EDPZ` | Nessuno `EDPTZ` | Ninguno `EDPT` | لا شيء `EDP` | Nenhum `EDPTZ` | 无 `EDPTZ` | agree with the noun it stands for |
| **Empty (slot)** | Vide `ED` | Leer `ED` | Vuoto `ED` | Vacía `ED` | فارغة `e` | Vazio `ED` | 空 `ED` | agrees with "slot": es, ar feminine |
| **Low (vibration)** | Faible `ED` | Niedrig `EDPT` | Bassa `EDP` | Baja `EPT` | منخفض `EP` | Baixa `EPT` | 弱 `o` | agrees with "vibration" |
| **Medium (vibration)** | Moyenne `ET` | Mittel `EDPT` | Media `EP` | Media `ET` | متوسط `EDP` | Média `ET` | 中 `o` |  |
| **High (vibration)** | Forte `e` | Hoch `EDPT` | Alta `EDPT` | Alta `ET` | مرتفع `o` | Alta `EPT` | 强 `o` |  |
| **Unavailable** | Indisponible `e` | Nicht verfügbar `e` | Non disponibile `e` | No disponible `e` | غير متاح `e` | Indisponível `e` | 不可用 `e` |  |
| **Unlimited** | Illimitée `ED` | Unbegrenzt `EDP` | Illimitata `e` | Ilimitada `e` | غير محدودة `e` | Ilimitada `e` | 无限制 `EDP` |  |
| **Smooth (filter)** | Lisse `e` | Weich `o` | Morbido `e` | Suave `e` | ناعم `e` | Suave `e` | 平滑 `e` |  |
| **Crisp (filter)** | Net `e` | Scharf `o` | Nitido `e` | Nítido `e` | حاد `e` | Nítido `e` | 锐利 `e` |  |

## 6. Save states

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Save state (noun)** | état `e` | Savestate `e` | stato `e` | estado `e` | الحالة `e` | estado `e` | 即时存档 `e` | a snapshot, not the game's save |
| **Save state (action)** | Sauvegarder l'état `ED` | Savestate speichern `ET` | Salva stato `EPTZ` | Guardar estado `EDPZ` | حفظ الحالة `EDPT` | Salvar estado `EDZ` | 保存即时存档 `e` |  |
| **Load state (action)** | Charger l'état `e` | Savestate laden `ET` | Carica stato `EPTZ` | Cargar estado `EDPZ` | تحميل الحالة `EDPT` | Carregar estado `EDZ` | 读取即时存档 `e` |  |
| **Slot** | Emplacement `e` | Slot `e` | Slot `e` | Ranura `e` | خانة `e` | Slot `e` | 插槽 `e` | RetroArch's ar "خانة الولاية" says "slot of the province" |
| **Save set** | Jeu de sauvegardes `o` | Speicherstand-Paket `o` | Set di salvataggi `o` | Conjunto de partidas `o` | مجموعة ملفات حفظ `o` | Conjunto de jogos salvos `o` | 存档集 `o` | a folder of practice saves |
| **Backup** | copie de sauvegarde `o` | Sicherung `e` | copia di backup `o` | copia de seguridad `e` | نسخة احتياطية `e` | cópia de segurança `e` | 备份 `e` |  |

## 7. Picture

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Fullscreen** | Plein écran `EPZ` | Vollbild `EPZ` | Schermo intero `EPZ` | Pantalla completa `EPZ` | ملء الشاشة `e` | Tela cheia `EP` | 全屏 `EZ` |  |
| **Widescreen** | Format large `o` | Breitbild `e` | Formato panoramico `o` | Formato panorámico `o` | شاشة عريضة `e` | Tela panorâmica `o` | 宽屏 `e` |  |
| **Resolution (internal)** | Résolution interne `ED` | Interne Auflösung `EDPZ` | Risoluzione interna `EDPZ` | Resolución interna `EDPZ` | الدقة الداخلية `EDP` | Resolução interna `EDPZ` | 内部分辨率 `EDPZ` | RAM and "scale" words mislead: call it resolution |
| **VSync** | Synchro verticale `ED` | V-Sync `EDP` | V-Sync `ED` | Sincronización vertical `ED` | المزامنة العمودية `e` | Sincronização vertical `e` | 垂直同步 `EDP` | keep "VSync" findable by search |
| **Frame rate** | Images par seconde `e` | Bildrate `e` | Frequenza dei fotogrammi `e` | Fotogramas por segundo `e` | معدل الإطارات `e` | Taxa de quadros `e` | 帧率 `e` |  |
| **Refresh rate** | Fréquence de rafraîchissement `e` | Bildwiederholrate `EP` | Frequenza di aggiornamento `e` | Frecuencia de actualización `EP` | معدل التحديث `EP` | Taxa de atualização `EP` | 刷新率 `EP` |  |
| **Texture filter** | Filtrage des textures `EP` | Texturfilter `EP` | Filtro texture `EP` | Filtrado de texturas `EDP` | تصفية النسيج `ED` | Filtragem de texturas `o` | 纹理过滤 `ED` |  |
| **Integer scale** | Échelle entière `o` | Ganzzahlige Skalierung `ET` | Scala intera `ET` | Escala entera `o` | تكبير بعدد صحيح `o` | Escala inteira `e` | 整数缩放 `ET` |  |
| **Brightness** | Luminosité `EP` | Helligkeit `EP` | Luminosità `EP` | Brillo `EP` | السطوع `o` | Brilho `EP` | 亮度 `EP` |  |
| **Contrast** | Contraste `EPT` | Kontrast `EPT` | Contrasto `EPT` | Contraste `EPT` | التباين `EPT` | Contraste `EPT` | 对比度 `EPT` |  |
| **Camera zoom out** (the English label) | Distance de la caméra `e` | Kameraabstand `e` | Distanza della telecamera `e` | Distancia de la cámara `e` | مسافة الكاميرا `e` | Distância da câmera `e` | 镜头距离 `o` | translate as "camera distance": "zoom" suggests nearer |
| **Colour vision** | Daltonisme `o` | Farbfehlsichtigkeit `o` | Daltonismo `o` | Daltonismo `o` | عمى الألوان `o` | Daltonismo `o` | 色觉辅助 `o` | values: Protanopia, Deuteranopia, Tritanopia |
| **Menu size** (was "Menu UI scale") | Taille du menu `o` | Menügröße `o` | Dimensioni del menu `o` | Tamaño del menú `o` | حجم القائمة `e` | Tamanho do menu `o` | 菜单大小 `o` |  |

## 8. Screens and windows

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Single-screen mode** | Un seul écran `EZ` | Einzelbildschirm `EZ` | Schermo singolo `EZ` | Pantalla única `EZ` | شاشة واحدة `o` | Tela única `EZ` | 单屏 `EZ` |  |
| **Separate windows** | Fenêtres séparées `EZ` | Getrennte Fenster `EZ` | Finestre separate `EZ` | Ventanas separadas `EZ` | نافذتان منفصلتان `o` | Janelas separadas `EZ` | 分离窗口 `EZ` |  |
| **Screen layout** | Disposition des écrans `EZ` | Bildschirmanordnung `EZ` | Disposizione degli schermi `EZ` | Disposición de las pantallas `o` | ترتيب الشاشات `o` | Disposição das telas `o` | 屏幕布局 `EZ` |  |
| **Swap screens** | Permuter les écrans `EZ` | Bildschirme tauschen `EZ` | Inverti schermi `EZ` | Intercambiar pantallas `EZ` | تبديل الشاشتين `o` | Trocar telas `EZ` | 交换屏幕 `EZ` |  |
| **Side by side** | Côte à côte `EZ` | Nebeneinander `EZ` | Affiancati `o` | Lado a lado `e` | جنبا إلى جنب `e` | Lado a lado `EZ` | 并排 `e` |  |
| **On-screen controls** | Commandes tactiles `EP` | Bildschirmtasten `e` | Comandi su schermo `o` | Controles en pantalla `e` | أزرار على الشاشة `o` | Controles na tela `e` | 屏幕按键 `e` |  |
| **Second display** | Deuxième écran externe `o` | Zweiter Monitor `o` | Secondo monitor `o` | Segundo monitor `o` | شاشة خارجية `e` | Segundo monitor `o` | 第二显示器 `o` |  |

## 9. Sound, background, updates, support

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Volume** | Volume `EDZ` | Lautstärke `EDTZ` | Volume `EDZ` | Volumen `EDTZ` | مستوى الصوت `ET` | Volume `EDZ` | 音量 `EDTZ` |  |
| **Audio device** | Périphérique de sortie `EZ` | Audiogerät `e` | Dispositivo audio `e` | Dispositivo de audio `e` | جهاز الصوت `e` | Dispositivo de áudio `e` | 音频设备 `e` |  |
| **In the background** | en arrière-plan `e` | im Hintergrund `e` | in background `e` | en segundo plano `e` | في الخلفية `e` | em segundo plano `e` | 后台 `e` | while another program has the focus |
| **Mute** | Couper le son `e` | Stummschalten `ET` | Silenzia `e` | Silenciar `EDPT` | كتم الصوت `e` | Silenciar `e` | 静音 `EDPT` |  |
| **Update (noun)** | mise à jour `EZ` | Update `EDZ` | aggiornamento `EZ` | actualización `EZ` | تحديث `e` | atualização `EZ` | 更新 `ED` |  |
| **Check for updates** | Rechercher des mises à jour `ED` | Nach Updates suchen `o` | Controlla aggiornamenti `o` | Buscar actualizaciones `EDZ` | البحث عن تحديثات `o` | Verificar atualizações `ED` | 检查更新 `EDZ` |  |
| **Install** | Installer `EDP` | Installieren `EDP` | Installa `EDP` | Instalar `EDP` | تثبيت `EDP` | Instalar `EDP` | 安装 `EDP` |  |
| **Remind me later** | Me rappeler plus tard `ED` | Später erinnern `o` | Ricorda più tardi `ED` | Recordar más tarde `ED` | ذكرني لاحقا `ED` | Lembrar mais tarde `e` | 稍后提醒 `o` |  |
| **Skip this version** | Ignorer cette version `o` | Diese Version überspringen `o` | Salta questa versione `o` | Omitir esta versión `o` | تخطي هذا الإصدار `o` | Pular esta versão `o` | 跳过此版本 `o` |  |
| **Bug report** | rapport de bug `o` | Fehlerbericht `e` | segnalazione di bug `e` | informe de errores `o` | تقرير الأخطاء `o` | relatório de erros `o` | 错误报告 `e` | the report itself stays in English (D5) |
| **Log file** | journal `EDT` | Protokolldatei `e` | file di log `e` | archivo de registro `e` | ملف السجل `o` | arquivo de log `o` | 日志文件 `e` |  |

## 10. Advanced

| English | French | German | Italian | Spanish | Arabic | Portuguese (BR) | Chinese (Simpl.) | Note |
|---|---|---|---|---|---|---|---|---|
| **Show FPS** | Afficher les FPS `o` | FPS anzeigen `ED` | Mostra FPS `ED` | Mostrar FPS `ED` | عرض FPS `o` | Mostrar FPS `ED` | 显示 FPS `ED` |  |
| **Prepare shaders** (was "Prewarm shaders") | Préparer les shaders `o` | Shader vorbereiten `o` | Prepara gli shader `o` | Preparar los shaders `o` | تجهيز المظللات `o` | Preparar os shaders `o` | 预编译着色器 `o` | say what it does: prepare / compile |
| **Game speed** (was "Emulation speed") | Vitesse du jeu `e` | Spielgeschwindigkeit `o` | Velocità di gioco `o` | Velocidad del juego `o` | سرعة اللعبة `o` | Velocidade do jogo `e` | 游戏速度 `e` | the port is not an emulator: say "game speed" |
| **Particles** | Particules `e` | Partikel `o` | Particelle `e` | Partículas `e` | الجسيمات `o` | Partículas `e` | 粒子效果 `o` |  |
| **Distance fog** | Brouillard `e` | Nebel `e` | Nebbia `e` | Niebla `e` | الضباب `e` | Névoa `e` | 远景雾 `o` |  |

## False friends found while checking

| Do not | Because |
|---|---|
| Italian "Inventario" for Items | it is the game's **Gear** page; Items is "Strumenti". In Spanish "Inventario" **is** Items and Gear is "Equipo" |
| French "manette +" for the D-pad (Nintendo's 3DS manual) | "manette" is the whole controller to a PC player |
| German "Spielstand" for save state | it is also the game's own save; Dolphin, PPSSPP and Azahar use it, RetroArch says "Savestate" and stays clear |
| Chinese 存档 alone for save state | it is the game's own save; 即时存档 is the snapshot |
| Spanish "Reiniciar" for Reset (a setting) | it means restart the game |
| German "Zurücksetzen" for "Reset game" | it can be read as wiping progress; the row restarts the game |
| Italian "Cancella" for Cancel | it means erase |
| Portuguese "controle" and "controles" | first is the gamepad, second the controls: never abbreviate |
| Arabic خانة الولاية (RetroArch, State Slot) | "slot of the province": a machine-translation error of "state" |
| Portuguese "Sem Limites" (Dolphin, Unbound) | "without limits": same kind of error |
| Any "emulation speed" | the port is not an emulator; call it the game's speed |

## Terms that a native speaker should judge first

Use the word in the tables until then.

1. Arabic slot: خانة (used here) or فتحة (more common in the emulators: Dolphin, PPSSPP, some RetroArch).
2. Arabic controller: وحدة التحكم (used here) or ذراع التحكم (Dolphin uses both).
3. Portuguese Circle Pad: "Botão Deslizante" is from the European manual; Azahar's Brazilian text keeps "Circle Pad".
4. Portuguese touch screen: "tela tátil"; no Nintendo-hosted Brazilian manual was found.
5. Chinese Circle Pad: 滑控钮 is iQue's official word; players and emulators often say 摇杆 (Azahar: 方向摇杆).
6. Portuguese and Chinese names for Items, Gear, Pouch: the two fan translations were not at hand. Compare with their
   screenshots or ask their makers, so that the menu and the game say the same.
7. German Backspace: "RÜCK" (used here, short enough for the footer) or "Rücktaste", as people say.
8. French save state: "état" (used here; Dolphin, PPSSPP) or "sauvegarde instantanée" (RetroArch: clearer, but twice as long).

## Sources

- The game's text in its five European languages, and the Arabic translation this repo ships. No game text is kept here, only
  single terms.
- Nintendo of Europe, New Nintendo 3DS / XL manuals: `https://www.nintendo.com/eu/media/downloads/support_1/new_nintendo_3ds/` files
  `NewNintendo3DS_NewNintendo3DSXL_OperationsManual_EUA.pdf` (de, fr), `..._EUB.pdf` (es, it, pt), `NewNintendo2DSXL_OperationsManual_POR.pdf` (pt).
- iQue 3DS XL manual (Simplified Chinese): `https://www.ique.com/3ds/support/iQue3dsxlmanual.pdf`.
- Microsoft Localization Style Guides: index `https://learn.microsoft.com/en-us/globalization/reference/microsoft-style-guides`.
- Dolphin `Languages/po`, PPSSPP `assets/lang`, Azahar `dist/languages` (no Arabic), all at master on 2026-12-22; RetroArch `intl/msg_hash_*.h` at v1.19.1.
  These are GPL works: they were used to check single words, not to copy sentences.
